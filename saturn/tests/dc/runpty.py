import pty,os,sys,signal
pid,fd=pty.fork()
if not pid: os.execvp(sys.argv[2],sys.argv[2:])
signal.signal(signal.SIGTERM,lambda *a:(os.kill(pid,9),os._exit(0)))
with open(sys.argv[1],"wb",0) as f:
    try:
        while True:
            b=os.read(fd,65536)
            if not b: break
            f.write(b.replace(b"\r",b""))
    except OSError: pass
