# Audio processing backends

Choose **File → Settings → Audio processing**. The preference is saved for this
computer, independently of projects. New sessions use **Automatic**:

1. NVIDIA CUDA, when a compatible NVIDIA driver and runtime compiler are installed.
2. AMD HIP, when a compatible AMD GPU and HIP runtime/compiler are installed.
3. OpenCL, the vendor-independent GPU path.
4. CPU, when no usable GPU backend is available.

**CPU** selects the existing implementation explicitly. Unsupported GPU choices
are disabled; hover their availability text for the detection error. A preference
saved on another machine falls back to CPU if its backend is unavailable.
Discovery, compilation, and a numerical startup check run on a background thread.
The menu initially shows “Checking GPU support…”. Switching backends invalidates
the synthesis caches and requests a background render. Playback can continue using
the previous completed audio until the new render is ready.

## Runtime requirements

No GPU SDK is required to build the app, and no GPU runtime is linked into the
executable. Optional libraries are loaded at runtime on Windows x64 and Linux x64.

| Backend | Requirements |
| --- | --- |
| CPU | None beyond the normal app requirements |
| OpenCL | GPU vendor's OpenCL driver/ICD, OpenCL 1.2 or newer, double precision |
| NVIDIA CUDA | NVIDIA driver plus NVRTC and its matching builtins; normally installed by the CUDA Toolkit. On Windows, `CUDA_PATH` locates the compiler DLLs. On Linux, make `libnvrtc.so` available to the loader. |
| AMD HIP | Supported AMD GPU, HIP runtime and HIPRTC; normally provided by the HIP SDK/ROCm. On Windows, `HIP_PATH` locates the SDK. Linux also checks `/opt/rocm/lib`. |

OpenCL covers NVIDIA, AMD, and Intel devices with the required capabilities.
Double precision preserves oscillator and phase-vocoder phase accuracy. Devices
without it use CPU. Vendor backends compile the same kernel algorithms; CUDA
uses native GPU binaries rather than PTX to avoid depending on the installed
driver accepting the compiler's newer PTX version. HIPRTC selects the current
device architecture. Missing libraries, unsupported architectures, compilation
errors, allocation failures, and driver errors leave the CPU implementation
available. A backend that fails during rendering is disabled for the session;
the failed operation is recomputed on CPU, and Automatic can use the next backend
for subsequent operations. Restart after changing drivers or installing an SDK.

## What runs where

This is a hybrid renderer, not an audio-device driver. GPU work stays on the app's
existing synthesis/edit/analysis workers. The audio callback never starts GPU
work or waits for it.

| Path | GPU work | CPU work |
| --- | --- | --- |
| Notes, all waveforms and pans | Per-sample oscillators, interpolated envelopes and colors, cell phases, limiter and fades | Gather active rows and runtime oscillator tables |
| Spectrum | Batched inverse FFT and overlap-add, limiter and fades | Build active complex-bin envelopes and phases |
| Spectrogram and voice analysis | Windowing, batched FFT, magnitude projection | Identify changed columns, prepare frequency mapping |
| Retained spectral edits | Windowing, FFT, bin attenuation, inverse FFT, delta overlap-add and normalization accumulation | Prepare masks; finish normalization and enforce retained bounds |
| Lasso pitch changes | FFT, phase vocoder, deterministic bin remapping, inverse FFT and overlap-add | Prepare frame centers and finish normalization |
| Instruments, all 28 engines | Voice oscillators, noise, envelopes, filters and saturation when a GPU backend is explicitly selected | Canonicalize the gesture and determine duration |
| Layer mixing / adding voices | Gain, summation and clipping | Schedule layers and prepare input buffers |
| Playback | None | Audio-device delivery, gain smoothing, transport and crossfades |

Automatic uses CPU for small operations (fewer than 16,384 work items), where
transfer and dispatch overhead can dominate. It also keeps sequential instrument
voice synthesis on CPU: one voice's filter/noise/phase state offers little GPU
parallelism. Explicit GPU selections dispatch these operations to the chosen GPU
as well. They can be slower than CPU, especially for instruments. Input processing,
rasterizing gestures, edit-history bookkeeping, file codecs and exports remain
CPU work. This setting does not move the entire application to the GPU.

GPU FFTs use the same float twiddle recurrence and butterfly order as CPU. Summation
order is fixed; no unordered floating-point atomics are used for overlapping audio
or phase-vocoder bins. Outputs are close, not promised bit-identical across
drivers/backends. Rendering remains deterministic on a fixed backend. Retained
audio passes through untouched until edited. No rendered data or GPU-specific
state is saved in `.ssk` files; existing stroke-only format rules still apply.

## Responsiveness and memory

Notes kernels process at most 32,768 output samples per dispatch, FFT operations
use bounded batches of 32–64 windows, and instrument kernels advance at most
1,024 samples before yielding to the driver. Cancellation is checked between
render batches. GPU tasks serialize per device, outside the UI and audio callback.
Temporary device buffers are released at task completion; there is no persistent
rendered-audio archive. Runtime oscillator tables and CPU staging buffers are
disposable. Large jobs still need host memory, transfers and temporary GPU memory;
this implementation does not promise that every operation becomes faster.

## Validation

`gpu_audio_tests` always checks CPU selection and missing-runtime fallback. On
available backends it verifies actual GPU dispatch, FFT output, all Notes waves,
pan and phase handling, full/incremental renders, all 28 instrument engines, both analysis
scales, Spectrum, retained spectral edits, both transpose modes in both directions,
layer mixing, cache invalidation, cancellation, and stroke-project save/reopen.
To require real hardware rather than allow unavailable-backend skips:

```powershell
.\build\Release\gpu_audio_tests.exe cuda opencl
```

The performance workload accepts an optional fourth argument:

```powershell
.\build\Release\stroke_performance_bench.exe 3 all cpu
.\build\Release\stroke_performance_bench.exe 3 all cuda
.\build\Release\stroke_performance_bench.exe 3 all opencl
```

It includes the existing five-second 1–2 kHz workload, all Notes waveforms,
centered/panned audio, Spectrum, incremental edits, retained edits and project
reconstruction. Compilation/discovery finishes before timing. Measurements include
host preparation and transfers; raster/probe timing is separate from audio timing.

Hardware validation in this session uses an RTX 5080, driver 610.88, CUDA Toolkit
13.4 and a Ryzen 7 5700X3D. Both CUDA and NVIDIA's OpenCL execute the kernels.
HIP is implemented but has **not been tested on AMD hardware**. OpenCL has not
been tested on Intel or AMD hardware here. Missing-runtime behavior is also tested
under Linux/WSL. See the timing table in [stroke synthesis performance](stroke-synthesis-performance.md).

Validation completed: Windows Release build and all 27 test suites, the GUI
`--smoke-test`, an additional hardware-required `gpu_audio_tests cuda opencl` run,
and all 25 Linux core suites. Linux reported no CUDA/HIP runtime and no OpenCL
platform, exercising the CPU fallback. No AMD hardware was available.

## API references and alternatives

- [OpenCL C specification](https://registry.khronos.org/OpenCL/specs/unified/html/OpenCL_C.html): portable kernels, optional double precision and contraction controls.
- [NVIDIA NVRTC](https://docs.nvidia.com/cuda/nvrtc/index.html): runtime compilation to native GPU code without invoking a host compiler.
- [CUDA Driver module API](https://docs.nvidia.com/cuda/cuda-driver-api/cuda_driver_api/group__CUDA__MODULE.html): loading and launching kernels.
- [AMD HIPRTC](https://rocm.docs.amd.com/projects/HIP/en/latest/how-to/hip_rtc.html): runtime compilation and current-device architecture selection.
- [cuFFT](https://docs.nvidia.com/cuda/cufft/index.html) is another FFT option. The initial implementation shares one radix-2 FFT across vendors to preserve the app's existing numerical order and avoid another runtime dependency.
- [Intel oneAPI/SYCL](https://www.intel.com/content/www/us/en/developer/articles/release-notes/oneapi-dpcpp/2026.html) is an alternative compiler ecosystem. Intel support here uses OpenCL rather than adding a separate required compiler/toolchain.


### Grand piano rendering

The CPU worker generates the same string modes and resonances for every backend. Grand Piano adds a seeded, decaying band of excitation, pitch settling and a four-path feedback network on the worker. The latest Grand adds a fast treble component, strike-dependent partial gains, board resonances and per-mode damping on the worker. The CPU and GPU paths use the same pitch-dependent barrel release. The worker also runs the midrange string and soundboard response before CPU or GPU voice filtering. Bass string modes and the short hammer-driven body response are calculated in the same worker pass for every backend. Unison Grand, Stage Grand, Bridge Grand, Room Grand and Dry Grand retain their previous responses. With an explicit GPU backend, the modal excitation initializes the voice buffer, and the shared kernel applies the hammer, barrel, envelope, filtering and drive. Automatic keeps single voices on CPU. The worker derives the stereo reflections from the finished voice for both audition and painting. The stereo mix honors hard pan. No modal buffer, impulse response or generated channel data enters the project file.
