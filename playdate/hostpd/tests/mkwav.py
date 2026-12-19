import math, struct, sys, wave

out = sys.argv[1]
for name, secs, rate in (("assets/beep.wav", 0.25, 22050), ("music/3.wav", 0.5, 44100)):
    w = wave.open(f"{out}/{name}", "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(b"".join(struct.pack("<h", int(8000 * math.sin(i * 0.1))) for i in range(int(rate * secs))))
    w.close()
