from pathlib import Path
import sys,subprocess,numpy as np
sys.path.insert(0,'build/scoredeps')
import onnxruntime as ort
root=Path(__file__).resolve().parent
audio=np.frombuffer(subprocess.check_output(['ffmpeg','-v','error','-i',next(root.glob('*.mp3')),'-map','0:a','-ac','1','-ar','16000','-f','f32le','-']),'<f4')
s=ort.SessionOptions()
s.intra_op_num_threads=4
model=ort.InferenceSession("build/scoredeps/piano.onnx",s,providers=['CPUExecutionProvider'])
print(model.get_inputs()[0].shape,[(o.name,o.shape) for o in model.get_outputs()],flush=True)
n=len(audio)//160
print(n)
audio=np.pad(audio,(16000,160000))
pred=[]
for k in range(0,n,800):
 res=model.run(None,{model.get_inputs()[0].name:audio[None,k*160:k*160+160000]})
 pred.append(np.array([v[0,100:900] for v in res[:4]]))

np.save('build/ref.npy',np.concatenate(pred,axis=1)[:,:n])
