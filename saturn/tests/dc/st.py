import os,subprocess,sys
S=os.environ['LAB']+'/'
i=0
for g in sys.argv[2:]:
    D=S+'recd/%s/'%g
    n=sorted(int(l.split()[2][:-1]) for l in open(D+'times.txt') if ' SAT ' in l and l.split()[2][:-1].isdigit())
    d=float(subprocess.run(['ffprobe','-v','quiet','-show_entries','packet=pts_time','-select_streams','v','-of','csv=p=0','-read_intervals','99999999999%+1',D+'rec.mkv'],capture_output=True,text=True).stdout.strip(', \n').split('\n')[-1].strip(',') or 0)
    st=float(subprocess.run(['ffprobe','-v','quiet','-show_entries','format=start_time','-of','csv=p=0',D+'rec.mkv'],capture_output=True,text=True).stdout or 0)
    ts=[float(l.split()[0]) for l in open(D+'times.txt') if ' SAT ' in l and l.split()[2][:-1].isdigit()]
    for k in range(8):
        t=ts[0]+(ts[-1]-ts[0])*(k+.7)/8.4-st
        subprocess.run(['ffmpeg','-loglevel','quiet','-y','-ss',str(max(t,0)),'-i',D+'rec.mkv','-vf',"scale=240:180,drawtext=text='%s %d':fontcolor=yellow:fontsize=16:x=2:y=2"%(g,n[0]+(n[-1]-n[0])*(k+.7)/8.4),'-frames:v','1',S+'hx/st-%03d.png'%i]); i+=1
subprocess.run(['ffmpeg','-loglevel','error','-y','-i',S+'hx/st-%03d.png','-vf','tile=8x%d'%len(sys.argv[2:]),'-frames:v','1',S+'hx/%s.png'%sys.argv[1]])
