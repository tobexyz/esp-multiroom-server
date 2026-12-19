#!/usr/bin/env python3
"""A stream for trying the server: serves a WAV file (16 bit stereo, 44.1 or 48 kHz) as an endless WAV stream, in real time, over HTTP.

usage: serve_wav.py [--port 8000] [file.wav]
Without a file it plays a quiet tone (a chord that changes every 4 seconds, so that two speakers out of step can be heard).
The address for the server is http://<this computer>:8000/stream.wav"""
import argparse, http.server, math, struct, time, wave


def tone(rate, seconds=16):
    frames = bytearray()
    notes = [(220.0, 277.18, 329.63), (196.0, 246.94, 293.66), (174.61, 220.0, 261.63), (196.0, 246.94, 293.66)]
    for i in range(rate * seconds):
        chord = notes[(i // (rate * 4)) % len(notes)]
        t = i / rate
        s = sum(math.sin(2 * math.pi * f * t) for f in chord) / 3.0
        edge = (i % (rate * 4)) / rate
        gain = min(1.0, edge / 0.05, (4.0 - edge) / 0.05) * 0.25
        v = int(s * gain * 32767)
        frames += struct.pack('<hh', v, v)
    return bytes(frames)


def load(path):
    if path is None:
        return 44100, tone(44100)
    with wave.open(path, 'rb') as w:
        if w.getnchannels() != 2 or w.getsampwidth() != 2 or w.getframerate() not in (44100, 48000):
            raise SystemExit('the file must be 16 bit stereo at 44100 or 48000 Hz')
        return w.getframerate(), w.readframes(w.getnframes())


def header(rate):
    return b'RIFF' + struct.pack('<I', 0xFFFFFFFF) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 2, rate, rate * 4, 4, 16) + b'data' + struct.pack('<I', 0xFFFFFFFF)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8000)
    ap.add_argument('file', nargs='?')
    args = ap.parse_args()
    rate, pcm = load(args.file)

    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.0'

        def do_GET(self):
            self.send_response(200)
            self.send_header('Content-Type', 'audio/wav')
            self.end_headers()
            try:
                self.wfile.write(header(rate))
                chunk = rate // 50 * 4  # 20 ms
                start = time.monotonic()
                sent = 0
                pos = 0
                while True:
                    end = pos + chunk
                    piece = pcm[pos:end] if end <= len(pcm) else pcm[pos:] + pcm[:end - len(pcm)]
                    pos = end % len(pcm)
                    self.wfile.write(piece)
                    sent += 1
                    delay = start + sent * 0.02 - time.monotonic()
                    if delay > 0:
                        time.sleep(delay)
            except (BrokenPipeError, ConnectionResetError):
                pass

        def log_message(self, *a):
            pass

    print('serving http://0.0.0.0:%d/stream.wav (%d Hz)' % (args.port, rate))
    http.server.ThreadingHTTPServer(('', args.port), Handler).serve_forever()


if __name__ == '__main__':
    main()
