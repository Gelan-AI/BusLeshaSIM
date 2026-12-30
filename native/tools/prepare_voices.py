"""Extract and master checked voice lines from a manifest of take/time ranges."""
import json
from pathlib import Path
import subprocess
import sys
import wave


def main():
    manifest, target = map(Path, sys.argv[1:3])
    target.mkdir(parents=True, exist_ok=True)
    records = json.loads(manifest.read_text())
    indices = []
    seen = set()
    for i, record in enumerate(records):
        key = record["key"]
        if key in seen or "\t" in key or "\n" in key:
            raise ValueError(f"Invalid or duplicate key: {key}")
        seen.add(key)
        start, end = record["start"], record["end"]
        if not 0 <= start < end or end - start > 10:
            raise ValueError(f"Invalid time range: {key}")
        name = f"voice-{i:02d}.wav"
        filters = ("highpass=f=155,lowpass=f=4000,acompressor=threshold=-19dB:ratio=2.2:attack=7:release=90,"
                   "volume=2dB,alimiter=limit=0.88:level=false,afade=t=in:st=0:d=0.021,"
                   f"afade=t=out:st={end-start-.05:.3f}:d=0.05")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", str(start), "-i", record["take"],
                        "-t", f"{end-start:.3f}", "-af", filters, "-ac", "1", "-ar", "22050",
                        "-c:a", "pcm_s16le", str(target / name)], check=True)
        with wave.open(str(target/name)) as speech:
            if speech.getnchannels() != 1 or speech.getframerate() != 22050 or speech.getnframes() < 5000:
                raise ValueError(f"Invalid WAV: {key}")
        indices.append(f"{key}\t{name}\n")
    (target/"voice-index.tsv").write_text("".join(indices), encoding="utf-8")
    print(f"{len(indices)} verified speech fragments")


if __name__ == "__main__":
    main()
