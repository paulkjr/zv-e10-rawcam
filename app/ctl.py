#!/usr/bin/env python3
"""Talk to the running RawCam app from a script.   ./ctl.py                      show the state
./ctl.py iso=640 shutter=160 noise=0.5 lut=/path/x.cube view=2 reload=1 record=1 photo=1 shot=/tmp/window.png"""
import json, os, sys, time
D = os.environ.get("RAWCAM_HOME") or os.path.dirname(os.path.abspath(__file__))
def tell(**c):
    s, f = D + "/state.json", D + "/command.json"
    if os.path.exists(s): os.remove(s)
    open(f + ".tmp", "w").write(json.dumps(c)); os.rename(f + ".tmp", f)
    for _ in range(40):
        time.sleep(0.1)
        if os.path.exists(s): return json.load(open(s))
    if os.path.exists(f): os.remove(f)
    sys.exit("RawCam does not answer (is it running?)")
if __name__ == "__main__":
    c = {}
    for a in sys.argv[1:]:
        k, v = a.split("=", 1)
        try: c[k] = float(v) if "." in v else int(v)
        except ValueError: c[k] = v
    print(json.dumps(tell(**c), indent=1))
