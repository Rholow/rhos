"""Contact sheet of extracted frames. usage: sheet.py FRAMEDIR OUT.jpg COLS [first last]"""
import sys, os, cv2, numpy as np
d, out, cols = sys.argv[1], sys.argv[2], int(sys.argv[3])
names = sorted(f for f in os.listdir(d) if f.startswith("t") and f.endswith(".jpg"))
if len(sys.argv) > 5: names = names[int(sys.argv[4]):int(sys.argv[5])]
tiles = []
for n in names:
    im = cv2.imread(f"{d}/{n}")
    cv2.putText(im, n[1:-4] + "s", (8, 28), cv2.FONT_HERSHEY_SIMPLEX, 0.9, (0, 255, 255), 2)
    tiles.append(im)
while len(tiles) % cols: tiles.append(np.zeros_like(tiles[0]))
rows = [np.hstack(tiles[i:i + cols]) for i in range(0, len(tiles), cols)]
sheet = np.vstack(rows)
s = 2000 / max(sheet.shape[:2])
if s < 1: sheet = cv2.resize(sheet, None, fx=s, fy=s, interpolation=cv2.INTER_AREA)
cv2.imwrite(out, sheet, [cv2.IMWRITE_JPEG_QUALITY, 85])
print(out, sheet.shape)
