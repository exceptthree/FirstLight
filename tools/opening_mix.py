"""Mix the local SAPI takes with the original stereo score. Output 48 kHz stereo."""
from pathlib import Path
from scipy import signal
import soundfile as sf
import numpy as np
import sys

tmp=Path(__file__).resolve().parents[1]/'build/opening'
fs=48000
out=np.zeros((round(9.6*fs),2))
def filt(x,typ,f,n=2):
    return signal.sosfilt(signal.butter(n,f,btype=typ,fs=fs,output='sos'),x,axis=0)
def level(x):
    return np.sqrt(np.mean(x*x)+1e-12)
def layer(x,t,amp=1,pan=0):
    i=round(t*fs)
    y=x[:len(out)-i,None]
    out[i:i+len(y)]+=amp*y*np.array([1-pan,1+pan])
for i,start in enumerate((.405,2.045,6.985)):
    voice,sr=sf.read(tmp/f'speech{i}.wav')
    indices=np.where(np.abs(voice)>.002)[0]
    v=voice[max(0,indices[0]-530):indices[-1]+1300]
    v=signal.resample_poly(v,fs,round(sr*[1.039,0.972,0.961][i]))
    v=filt(filt(v,'high',105),'low',9500,4)
    v+=filt(v,'bandpass',[280,920])*.20-filt(v,'bandpass',[3800,8000])*.2
    env=np.sqrt(abs(signal.sosfiltfilt(signal.butter(2,16,fs=fs,output='sos'),v*v)))
    v*=np.power(.107/(.040+env),.61)
    v*=.135/level(v)
    v=.80*np.tanh(v/.80)
    layer(v,start,.95)
    for j,detune in enumerate((.9925,1.0075)):
        dupe=signal.resample(v,round(len(v)*detune))
        layer(filt(dupe,'bandpass',[380,5500]),start+.012+.007*j,.085,2*j-1)
    # Close, damped reflections, no large hall tail.
    for dt,db,p in [(.044,.066,-.63),(.075,.037,.78),(.110,.022,.25),(.153,.013,-.38)]:
        layer(filt(v,'bandpass',[440,4500]),start+dt,db,p)
    print(i,'voice',start,round(start+len(v)/fs,3))
sf.write(tmp/'voice.wav',out,fs,subtype='PCM_24')
if '--voice' in sys.argv:sys.exit(0)
score,sr=sf.read(tmp/'bed.wav')
assert sr==fs and score.shape==out.shape
print('max/rms voice',abs(out).max(),level(out),'bed',abs(score).max(),level(score))
duck=signal.sosfiltfilt(signal.butter(2,3,fs=fs,output='sos'),out[:,0]**2)
duck=np.clip(duck/.006,0.,1.)
mix=out+score*(1.-.18*duck[:,None])
mix=.945*np.tanh(mix/.945)
sf.write(tmp/'opening.wav',mix,fs,subtype='PCM_24')
print('mix',abs(mix).max(),level(mix))
