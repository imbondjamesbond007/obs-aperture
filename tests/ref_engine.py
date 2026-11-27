"""Python reference masks for the engine tests (same pre/post-processing as src/prepost.c)."""
import os, sys, numpy as np, onnxruntime as ort
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
models = os.path.join(root, 'deps', 'models')
out_dir = os.path.join(root, 'build'); os.makedirs(out_dir, exist_ok=True)
def load(w, h):
    return np.fromfile(os.path.join(root, 'tests', 'data', f'astronaut_{w}x{h}.rgba'), np.uint8).reshape(h, w, 4)
so = ort.SessionOptions(); so.intra_op_num_threads = 1
mp = ort.InferenceSession(os.path.join(models, 'mediapipe.onnx'), so)
x = (load(256, 144)[..., :3].astype(np.float32) / 255.0)[None]
lg = mp.run(None, {'input_1:0': x})[0][0]
fast = np.rint(np.clip(1.0 / (1.0 + np.exp(lg[..., 0] - lg[..., 1])), 0, 1) * 255).astype(np.uint8)
fast.tofile(os.path.join(out_dir, 'ref_fast.u8'))
rvm = ort.InferenceSession(os.path.join(models, 'rvm_mobilenetv3_fp32.onnx'), so)
src = (load(640, 360)[..., :3].astype(np.float32) / 255.0).transpose(2, 0, 1)[None]
rec = [np.zeros((1, 1, 1, 1), np.float32)] * 4
for _ in range(3):
    _, pha, *rec = rvm.run(None, {'src': src, 'r1i': rec[0], 'r2i': rec[1], 'r3i': rec[2], 'r4i': rec[3],
                                  'downsample_ratio': np.array([0.5], np.float32)})
hq = np.rint(np.clip(pha[0, 0], 0, 1) * 255).astype(np.uint8)
hq.tofile(os.path.join(out_dir, 'ref_hq.u8'))
if '--probe' in sys.argv:
    print('fast (128,50)', fast[50, 128], '(128,72)', fast[72, 128], '(5,5)', fast[5, 5], 'mean', fast.mean())
    print('hq (320,125)', hq[125, 320], '(320,180)', hq[180, 320], '(10,10)', hq[10, 10], 'mean', hq.mean())
