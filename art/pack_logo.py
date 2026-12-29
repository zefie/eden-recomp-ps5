# pack_logo.py VIDEO: packs logo_video.py's video into ps5/logo.bin, shown between the Ubisoft and Q logos:
# u32 pictures, u32 rate, u32 bytes of sound, u32 size of each JPEG; the JPEGs; the sound (48 kHz stereo s16).
import glob, os, struct, subprocess, sys, tempfile
P = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
V = sys.argv[1]
with tempfile.TemporaryDirectory() as t:
    subprocess.run(['ffmpeg', '-v', 'error', '-i', V, '-vf', 'fps=24,scale=1280:720:in_color_matrix=bt709:out_color_matrix=bt601:out_range=pc',
                    '-q:v', '3', '-pix_fmt', 'yuvj420p', t + '/%04d.jpg'], check=True)
    sound = subprocess.run(['ffmpeg', '-v', 'error', '-i', V, '-f', 's16le', '-ac', '2', '-ar', '48000', '-'], check=True, capture_output=True).stdout
    pictures = [open(f, 'rb').read() for f in sorted(glob.glob(t + '/*.jpg'))]
with open(P + '/ps5/logo.bin', 'wb') as f:
    f.write(struct.pack('<III', len(pictures), 24, len(sound)) + b''.join(struct.pack('<I', len(p)) for p in pictures) + b''.join(pictures) + sound)
print(len(pictures), 'pictures,', os.path.getsize(P + '/ps5/logo.bin'), 'bytes')
