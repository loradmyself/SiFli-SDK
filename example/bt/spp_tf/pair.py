"""Usage: python pair.py COM13 COM37 'L:info' 'U:info' 2"""
import sys
import time
import serial


def run():
    ports = {}
    for tag, name in zip('LU', sys.argv[1:3]):
        s = serial.Serial(None, 1000000, timeout=0.05)
        s.port = name
        s.dtr = s.rts = False
        s.open()
        ports[tag] = s
    pending = dict.fromkeys(ports, b'')
    for step in sys.argv[3:]:
        if ':' in step:
            tag, cmd = step.split(':', 1)
            if not cmd.startswith(('spp ', 'lecard ')):
                cmd = 'btsd ' + cmd
            print(tag, cmd, flush=True)
            ports[tag].write(('\r' + cmd + '\r').encode())
            end = time.monotonic() + 0.18
        else:
            end = time.monotonic() + float(step)
        while time.monotonic() < end:
            for tag, s in ports.items():
                lines = (pending[tag] + s.read(s.in_waiting or 1)).split(b'\n')
                pending[tag] = lines.pop()
                for line in lines:
                    if any(w in line.lower() for w in (b'btsd', b'tx=', b'connect', b'assert', b'fail', b'error', b'addr', b'pair')):
                        print(tag, line.decode(errors='replace').strip()[:150], flush=True)
    for s in ports.values():
        s.close()


if __name__ == '__main__':
    run()
