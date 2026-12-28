# is there a character in the file that a terminal acts on, or that changes how the line reads?
python3 -I - "$1" <<'P'
import sys, unicodedata
text = open(sys.argv[1], encoding="utf-8").read()
bad = sorted({"U+%04X" % ord(c) for c in text if c != "\n" and unicodedata.category(c) in ("Cc", "Cf", "Zl", "Zp")})
print("clean" if not bad and text else "found " + " ".join(bad))
P
