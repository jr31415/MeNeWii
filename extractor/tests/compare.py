"""Compares the desktop build's output with the Wii build's, file by file.
Rendered music may differ by rounding (different maths libraries), so WAVs get a tolerance."""
import array, os, re, sys
a, b = sys.argv[1:3]
def tree(r): return {os.path.relpath(os.path.join(d, f), r) for d, _, fs in os.walk(r) for f in fs if not f.startswith("._")} - {"log.txt"}
A, B = tree(a), tree(b); bad = [f"only desktop: {x}" for x in sorted(A - B)] + [f"only Wii: {x}" for x in sorted(B - A)]; same = near = 0; worst = 0
num = re.compile(rb"-?\d+\.?\d*(?:e[-+]?\d+)?")
for f in sorted(A & B):
    x, y = open(f"{a}/{f}", "rb").read(), open(f"{b}/{f}", "rb").read()
    if x == y: same += 1; continue
    ok = False
    if f.endswith(".wav") and len(x) == len(y):
        h = x.find(b"data", 0, 200) + 8; p, q = array.array("h", x[h:]), array.array("h", y[h:]); m = max(abs(i - j) for i, j in zip(p, q)); worst = max(worst, m); ok = x[:h] == y[:h] and m <= 64
    elif f.endswith(".json") and num.sub(b"#", x) == num.sub(b"#", y): ok = all(abs(float(i) - float(j)) <= 1e-5 * max(1, abs(float(i))) for i, j in zip(num.findall(x), num.findall(y)))
    if ok: near += 1
    else: bad.append(f"differs: {f} ({len(x)} vs {len(y)} bytes)")
print(f"{same} identical, {near} equal within rounding (largest sample difference {worst}), {len(bad)} problems"); print("\n".join(bad[:15])); sys.exit(bool(bad))
