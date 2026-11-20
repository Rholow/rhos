"""Extract frames from a test video: one contact sheet per time range plus individual frames.
usage: frames.py VIDEO OUTDIR [step_seconds]"""
import sys, os, cv2
video, out = sys.argv[1], sys.argv[2]
step = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
os.makedirs(out, exist_ok=True)
cap = cv2.VideoCapture(video)
fps = cap.get(cv2.CAP_PROP_FPS); n = int(cap.get(cv2.CAP_PROP_FRAME_COUNT))
w, h = int(cap.get(3)), int(cap.get(4))
print(f"fps={fps:.2f} frames={n} dur={n / fps:.1f}s size={w}x{h}")
t = 0.0
while t < n / fps:
    cap.set(cv2.CAP_PROP_POS_MSEC, t * 1000)
    ok, frame = cap.read()
    if not ok: break
    s = 1280 / max(frame.shape[:2])
    if s < 1: frame = cv2.resize(frame, None, fx=s, fy=s, interpolation=cv2.INTER_AREA)
    cv2.imwrite(f"{out}/t{t:06.2f}.jpg", frame, [cv2.IMWRITE_JPEG_QUALITY, 88])
    t += step
print("ok")
