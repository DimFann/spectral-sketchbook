#pragma once
#include "DeferredCleanup.h"
#include <array>
#include <bitset>
#include <vector>
#include <iterator>
#include <algorithm>

namespace drawdaw {
// Persistent rows of small time pages. Copies share immutable backing; a write
// detaches only its row table and 128-cell page. Unpainted space is virtual.
template<class T> class PagedGrid {
    static constexpr size_t pageSize=128;
    struct Page {std::array<T,pageSize> values;std::bitset<pageSize> written;explicit Page(T value) {values.fill(value);}};
    struct Row {std::vector<std::shared_ptr<Page>> pages;};
    struct Storage {std::vector<std::shared_ptr<Row>> rows;};
    std::shared_ptr<Storage> storage=deferredShared<Storage>();
    size_t columns=0,count=0;
    T defaultValue{};
    void detach() {if(storage.use_count()!=1) storage=deferredShared<Storage>(*storage);}
    const Page* page(size_t index) const {
        if(index>=count || !columns) return nullptr;
        size_t row=index/columns,p=(index%columns)/pageSize;
        if(row>=storage->rows.size() || !storage->rows[row] || p>=storage->rows[row]->pages.size()) return nullptr;
        return storage->rows[row]->pages[p].get();
    }
public:
    PagedGrid()=default;
    PagedGrid(size_t width,size_t rows,T value):columns(width),count(width*rows),defaultValue(value) {}
    PagedGrid(const std::vector<T>& values) {assign(values);}
    PagedGrid(std::vector<T>&& values) {assign(values);}
    PagedGrid& operator=(const std::vector<T>& values) {assign(values);return *this;}
    PagedGrid& operator=(std::vector<T>&& values) {assign(values);return *this;}
    size_t size() const {return count;}
    bool empty() const {return count==0;}
    bool shares(const PagedGrid& other) const {return (!count && !other.count) || (count==other.count && columns==other.columns && defaultValue==other.defaultValue && storage==other.storage);}
    // Number of cells that can be skipped without reading values when comparing
    // snapshots. Different strides fall back to the caller's logical row scan.
    size_t sharedSpan(const PagedGrid& other,size_t index) const {
        if(!columns || columns!=other.columns || defaultValue!=other.defaultValue || index>=count || index>=other.count || page(index)!=other.page(index)) return 0;
        return std::min({pageSize-index%columns%pageSize,columns-index%columns,std::min(count,other.count)-index});
    }
    bool has(size_t index) const {auto* p=page(index);return p && p->written[(index%columns)%pageSize];}
    const T& operator[](size_t index) const {auto* p=page(index);return p?p->values[(index%columns)%pageSize]:defaultValue;}
    T& operator[](size_t index) {
        detach();size_t row=index/columns,col=index%columns,p=col/pageSize;
        if(storage->rows.size()<=row) storage->rows.resize(row+1);
        auto& line=storage->rows[row];if(!line) line=std::make_shared<Row>();else if(line.use_count()!=1) line=std::make_shared<Row>(*line);
        if(line->pages.size()<=p) line->pages.resize(p+1);
        auto& block=line->pages[p];if(!block) block=std::make_shared<Page>(defaultValue);else if(block.use_count()!=1) block=std::make_shared<Page>(*block);
        block->written.set(col%pageSize);return block->values[col%pageSize];
    }
    void reset(size_t width,size_t rows,T value=T{}) {storage=deferredShared<Storage>();columns=width;count=width*rows;defaultValue=value;}
    void clear() {reset(0,0);}
    void assign(size_t size,T value) {reset(size,1,value);}
    void assign(const std::vector<T>& values) {reset(values.size(),1);for(size_t i=0;i<count;++i) (*this)[i]=values[i];}
    void resize(size_t size) {resize(size,T{});}
    void resize(size_t size,T value) {
        if(size==count) return;
        if(!count) {reset(size,1,value);return;}
        auto previous=*this;reset(size,1,value);for(size_t i=0;i<std::min(size,previous.size());++i) (*this)[i]=previous[i];
    }
    void reshape(size_t width,size_t rows) {
        if(columns==width && count==width*rows) return;
        if(storage->rows.empty()) {columns=width;count=width*rows;return;}
        if(count && count!=columns*rows) {
            // A loaded linear payload is laid out into rows on its worker.
            auto previous=*this;reset(width,rows,defaultValue);
            for(size_t i=0;i<std::min(count,previous.size());++i) (*this)[i]=previous[i];return;
        }
        if(width<columns) {
            detach();
            for(size_t row=0;row<storage->rows.size();++row) if(storage->rows[row]) {
                auto line=std::make_shared<Row>(*storage->rows[row]);
                if(line->pages.size()>(width+pageSize-1)/pageSize) line->pages.resize((width+pageSize-1)/pageSize);
                if(width%pageSize && !line->pages.empty() && line->pages.back()) {
                    auto block=std::make_shared<Page>(*line->pages.back());
                    for(size_t c=width%pageSize;c<pageSize;++c) {block->values[c]=defaultValue;block->written.reset(c);}line->pages.back()=std::move(block);
                }
                storage->rows[row]=std::move(line);
            }
        }
        columns=width;count=width*rows;
    }
    operator std::vector<T>() const {std::vector<T> result(count);for(size_t i=0;i<count;++i) result[i]=(*this)[i];return result;}
    size_t retainedBytesComparedTo(const PagedGrid& next) const {
        if(shares(next)) return 0;
        size_t bytes=sizeof(Storage)+storage->rows.size()*sizeof(std::shared_ptr<Row>);
        for(size_t row=0;row<storage->rows.size();++row) {
            auto& line=storage->rows[row];if(!line) continue;
            const Row* other=row<next.storage->rows.size()?next.storage->rows[row].get():nullptr;
            if(line.get()==other) continue;
            bytes+=sizeof(Row)+line->pages.size()*sizeof(std::shared_ptr<Page>);
            for(size_t p=0;p<line->pages.size();++p) if(line->pages[p] && (!other || p>=other->pages.size() || line->pages[p]!=other->pages[p])) bytes+=sizeof(Page);
        }
        return bytes;
    }
    bool operator==(const PagedGrid& other) const {
        if(shares(other)) return true;
        if(count!=other.count) return false;
        for(size_t i=0;i<count;) {
            if(columns==other.columns && defaultValue==other.defaultValue && page(i)==other.page(i)) {i+=std::min({pageSize-i%columns%pageSize,columns-i%columns,count-i});continue;}
            if((*this)[i]!=other[i]) return false;++i;
        }
        return true;
    }
    template<bool Const> class Iterator {
        using Grid=std::conditional_t<Const,const PagedGrid,PagedGrid>;
        Grid* grid=nullptr;ptrdiff_t index=0;
    public:
        using iterator_category=std::random_access_iterator_tag;using value_type=T;using difference_type=ptrdiff_t;
        using reference=std::conditional_t<Const,const T&,T&>;using pointer=std::conditional_t<Const,const T*,T*>;
        Iterator()=default;Iterator(Grid* g,ptrdiff_t i):grid(g),index(i) {}
        reference operator*() const {return (*grid)[size_t(index)];}
        pointer operator->() const {return &**this;}
        reference operator[](ptrdiff_t n) const {return (*grid)[size_t(index+n)];}
        Iterator& operator++() {++index;return *this;}Iterator operator++(int) {auto old=*this;++*this;return old;}
        Iterator& operator--() {--index;return *this;}Iterator operator--(int) {auto old=*this;--*this;return old;}
        Iterator& operator+=(ptrdiff_t n) {index+=n;return *this;}Iterator& operator-=(ptrdiff_t n) {index-=n;return *this;}
        friend Iterator operator+(Iterator i,ptrdiff_t n) {return i+=n;}friend Iterator operator+(ptrdiff_t n,Iterator i) {return i+=n;}
        friend Iterator operator-(Iterator i,ptrdiff_t n) {return i-=n;}friend ptrdiff_t operator-(Iterator a,Iterator b) {return a.index-b.index;}
        auto operator<=>(const Iterator&) const=default;
    };
    using iterator=Iterator<false>;using const_iterator=Iterator<true>;
    iterator begin() {return {this,0};}iterator end() {return {this,ptrdiff_t(count)};}
    const_iterator begin() const {return {this,0};}const_iterator end() const {return {this,ptrdiff_t(count)};}
};
}
