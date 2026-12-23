"""FirstLight  /  optical access sequence

Render the voice-free sound design to build/opening/bed.wav.  No samples,
sound fonts or reference files are required.  Run with numpy and scipy.
"""
from pathlib import Path
import numpy as np
from scipy import signal
from scipy.io.wavfile import write

SR = 48000
LENGTH = 9.6
TAU = 2 * np.pi
UNIT = 60 / 100
F = 46.2493  # F#1
C = F * 2 ** (7/12)
mix = np.zeros((round(LENGTH * SR), 2))
room = np.zeros_like(mix)
rng = np.random.default_rng(1706)


def clock(seconds):
    return np.arange(round(SR * seconds)) / SR


def fade(t, a, b):
    x = np.clip((t - a) / (b - a), 0, 1)
    return x*x*(3 - 2*x)


def taper(t, atk, rel):
    return fade(t, 0, atk) * fade(t, t[-1], t[-1] - rel)


def unit(x):
    return x / max(1.e-12, np.abs(x).max())


def band(x, lo, hi, order=3):
    biquad = signal.butter(order, (lo, hi), btype="bandpass", fs=SR, output="sos")
    return signal.sosfilt(biquad, x)


def air(t, lo, hi):
    x = band(rng.normal(size=t.size), lo, hi)
    return x / (np.sqrt(np.mean(x*x)) + 1.e-12)


def emit(time, x, gain, pan=0, send=0):
    start = round(time * SR)
    n = min(len(x), len(mix) - start)
    if n <= 0:
        return
    # Keep centre gain at unity. Send asymmetric early reflections to the room.
    pos = np.asarray(pan) * np.pi/4 + np.pi/4
    audio = unit(x) * gain * np.sqrt(2.)
    stereo = np.column_stack((audio * np.cos(pos), audio * np.sin(pos)))[:n]
    mix[start:start+n] += stereo
    room[start:start+n] += send * stereo


def relay(when, gain, pan=0, pitch=1):
    """Ceramic key bottoming out, brief spring return."""
    t = clock(.058)
    for delay, scale, speed in ((0., .65, 1.24), (.008, 1., 1), (.031, .31, 1.06)):
        s = t * speed * pitch
        x = (.95 * air(t, 4750, 12200) * np.exp(-s*730)
             + .23 * air(t, 3850, 7500) * np.exp(-s*230)
             + .23 * np.sin(TAU*5060*s) * np.exp(-s*520)
             + .11 * np.sin(TAU*489*s) * np.exp(-s*190))
        emit(when+delay, taper(t, .00014, .01)*x, gain*scale*.84, pan, .26)


def chirp(when, gain, pan, start, end, length):
    """Tiny frequency-step sweeps, lightly smoothed at segment boundaries."""
    t = clock(length)
    p = t/t[-1]
    q = np.rint((1 - (1-p)**2)*8)/8
    f = start * (end/start) ** q
    angle = TAU * np.cumsum(f)/SR
    x = (np.sin(angle) + .16*np.sin(angle*1.73))*(1 - .76*p)
    emit(when, taper(t, .0007, length*.18)*x, gain, pan, .52)


def lens(when, base, gain, pan, decay):
    """Inharmonic glass shell with a little pitch drift on the attack."""
    t = clock(4.5*decay)
    for i, (ratio, a, d) in enumerate(((1, 1., 1.), (1.004, .39, 1.2),
                                       (2.11, .34, .56), (2.84, .16, .32),
                                       (4.93, .07, .2), (.5, .27, .43))):
        if ratio*base > 13900:
            continue
        cycles = t*base*ratio + .036*(1-np.exp(-230*t))
        tone = np.sin(TAU*cycles) * np.exp(-t/(decay*d))
        emit(when, taper(t, .0016, decay*.4)*tone, gain*a,
             pan if not i % 2 else -pan, .53)


def gate(when, gain, pitch=1):
    """A tiny optical scan, then two pairs of resonating partials."""
    relay(when, .11*gain, -.16, pitch)
    chirp(when+.009, .064*gain, -.17, 9970*pitch, 5930*pitch, .012)
    lens(when+.034, C*73*pitch, .018*gain, .17, .041)
    lens(when+.042, C*104*pitch, .012*gain, .17, .031)
    chirp(when+.067, .035*gain, .29, 3100*pitch, 6280*pitch, .009)
    lens(when+.078, F*121*pitch, .018*gain, .32, .048)
    lens(when+.14, F*116*pitch, .014*gain, -.09, .026)


def scan(when, length, gain, direction):
    """A rack of individually excited optical vanes rotating through the field."""
    t = clock(length)
    p = t / t[-1]
    env = np.sin(np.pi*p)**3 * (1+.11*np.cos(TAU*(8*p + 8*p*p)))
    sweep = 1.3*np.sin(np.pi*p)**3 + .04
    path = direction * (fade(p, .06, .92)*1.55 - .775)
    n = air(t, 280, 1230) + .48 * air(t, 2400, 7120)*sweep
    phase = TAU*np.cumsum(570 + 1150*p - 650*fade(p, .41, .8))/SR
    x = (.3 * np.sin(phase) + .19*np.sin(phase*2.12) + n)*env
    emit(when, x, gain*.42, path, .38)
    for k in range(10):
        u = (k/10)**.65
        b = clock(.031)
        tick = taper(b, .00034, .02) * np.exp(-335*b)*air(b, 3450, 10240)
        emit(when+length*(.05+u*.88), tick, gain*(.1+.28*np.sin(np.pi*u)),
             direction*(u-.5), .2)


def kick(when, gain):
    t = clock(.42)
    phase = TAU*(F*t + 1.49*(1-np.exp(-t*55)) + .355*(1-np.exp(-t*460)))
    env = np.exp(-4.2*t - 16*t*t)*fade(t, .415, .26)
    x = (np.sin(phase) + .188*np.sin(phase*2+.43)*np.exp(-6*t))*env
    x = np.tanh(x*1.54)
    emit(when, x*taper(t, .0011, .05), gain)
    # Short, low-mid knock gives the pulse definition on a laptop speaker.
    tok = (air(t, 680, 1840)*.22 + air(t, 2500, 4100)*.064
           + np.sin(phase*2.85)) * np.exp(-t*93)
    emit(when, tok*taper(t, .0009, .07), gain*.18, 0, .16)


def bass(when, note, length, gain, slide):
    """Saturated sine with delayed harmonics, gentle envelope and portamento."""
    t = clock(length)
    p = t / length
    f = note + (slide-note)*fade(p, .44, .94)
    phase = TAU*np.cumsum(f)/SR
    m = np.exp(-7*t)
    env = taper(t, min(.018, length/8), min(.063, length/4)) * (1.-.21*p)
    wave = (.96*np.sin(phase) + (.18+.16*m)*np.sin(phase*2-.34)
            + (.11+.12*m)*np.sin(phase*3+.75) + .076*m*np.sin(phase*6)
            + .025*m*np.sin(phase*7+.24))
    emit(when, np.tanh(wave*1.24)*env, gain)
    for sign in (-1, 1):
        s = phase*(1+sign*.0047) + sign*.08
        wide = np.sin(3*s) + .36*np.sin(4*s) + .3*m*np.sin(7*s-.45)
        emit(when, wide*env, gain*.069, sign*.71, .16)


def packet(when, base, gain, pan):
    t = clock(.2)
    # Muted FM pings ricochet in the far field.
    ph = TAU*t*base
    x = np.sin(ph + 1.4*np.exp(-t*45)*np.sin(ph*2.02))
    x *= taper(t, .0017, .055)*np.exp(-t*27)
    for i in range(3):
        emit(when+i*UNIT*.375, x, gain*.31**i, pan*(-1)**i, .63)


def vapor(when, length, gain):
    t = clock(length)
    p = t/t[-1]
    e = taper(t, length*.55, length*.45)
    for k, side in enumerate((-1, 1)):
        origin = .07*side
        s = np.sin(TAU*(.51*t + origin))
        a = TAU*F*(2.997*t+.018*s)
        b = TAU*C*(4.002*t-.012*s)
        x = (.85*np.sin(a)+.51*np.sin(b)+.3*np.sin(a*4.012)
             + .23*np.sin(b*2.008) + .11*air(t, 470, 9740))
        emit(when, x*e, gain, .75*side, .37)


def score():
    # Sparse startup. Voice is mixed separately at .45, 2.05 and 7.0 s.
    # Leave device startup headroom because the player syncs late WASAPI packets to video.
    relay(.169, .132, -.12)
    chirp(.186, .047, .08, 2420, 4575, .019)
    lens(.221, C*16, .026, -.15, .091)
    lens(.287, C*32, .012, .22, .072)
    relay(.342, .043, .38, 1.32)
    relay(.923, .047, -.46, .9)
    gate(1.576, 1.)
    relay(1.914, .073, .31, .77)
    relay(2.603, .063, -.23)
    relay(2.657, .037, .28, 1.2)
    relay(3.184, .079, .2, .93)
    chirp(3.218, .031, .11, 2920, 4610, .014)
    scan(3.125, .58, .081, -1)
    vapor(2.978, .889, .036)

    # Kick/sub are centred. Gaps between them leave the downbeats clean.
    for i, level in enumerate((1., .87, .96, .92, .9, 1., .57, .5, .42)):
        when = 3.6 + UNIT*i
        kick(when, level*.339)
        if i < 5:
            relay(when+.297, .047 if i % 2 else .031, (-1)**i*.34, 1.07)
        if i in (1, 3, 4):
            chirp(when+.444, .021, .45, 5430, 2740, .021)

    for start, fundamental, duration, gain, end in (
        (.26, F, .136, .62, F), (.52, F, .147, .71, F),
        (.773, F*2, .151, .77, F*1.94),
        (1.28, F, .137, .73, F), (1.53, F*2, .123, .69, F*1.84),
        (1.78, F, .158, .87, F),
        (2.3, F, .112, .76, F), (2.52, F*2, .136, .63, C),
        (2.77, F*2, .133, .71, F*1.94),
        (3.29, F, .118, .71, F), (3.53, F, .125, .67, F),
        (3.77, C, .152, .77, F*1.333),
        (4.28, F*.89, .25, .8, F), (4.723, F, .143, .71, F*1.12),
        (5.28, F, .356, .73, F), (6.36, F*2, .309, .46, F*2),
        (7.35, C, .327, .43, C), (8.27, F, .561, .55, F)):
        bass(3.6+UNIT*start, fundamental, duration, gain*.241, end)

    relay(3.606, .068, 0, .81)
    for start, note, gain, pos in (
        (.51, F*8, .036, -.47), (.751, C*8, .027, .54),
        (1.52, F*8, .042, .36), (2.01, F*16, .036, -.42),
        (2.751, C*8, .031, -.28), (3.54, C*8, .033, .35),
        (3.79, C*16, .025, -.37), (4.5, F*16, .032, .41),
        (4.74, C*16, .028, -.29)):
        packet(3.6+start*UNIT, note, gain*.55, pos)
    scan(4.442, .666, .094, 1)
    gate(4.804, .614, .75)
    scan(5.602, .736, .096, -1)
    vapor(5.574, 1.489, .043)
    relay(6.004, .093, -.13, .89)
    for idx in range(5):
        relay(6.233+.115*idx-.009*idx*idx, .025+.007*idx, idx/5-.4, .87+.085*idx)

    # A clean two-part spectral mark as the final lockup settles.
    relay(6.599, .139, .04, .78)
    chirp(6.612, .052, .06, 2940, 4450, .017)
    lens(6.605, C*8, .054, -.14, .215)
    lens(6.743, F*16, .043, .14, .313)
    lens(6.752, F*32, .016, -.22, .287)
    vapor(6.24, 3.37, .047)
    relay(8.68, .049, .22, 1.19)
    packet(8.699, F*16, .024, -.23)
    lens(8.782, C*16, .014, .21, .149)


def finish():
    # Decorrelated glass room with a small number of distinct early reflections.
    t = clock(.72)
    for side in range(2):
        ir = air(t, 370, 7850)*fade(t, .012, .05)*np.exp(-10*t)
        ir *= .4/np.linalg.norm(ir)
        for i in range(7):
            ir[round((.008 + i*.012 + rng.uniform(0, .009))*SR)] += (-1)**i*.25*.83**i
        source = room[:,side]*.48 + room[:,1-side]*.52
        mix[:,side] += signal.fftconvolve(source, ir)[:len(mix)]
    out = signal.sosfilt(signal.butter(2, 27, btype="high", fs=SR, output="sos"), mix, axis=0)
    out *= taper(clock(LENGTH), .003, .89)[:, None]
    dest = Path(__file__).resolve().parents[1] / 'build' / 'opening' / 'bed.wav'
    dest.parent.mkdir(parents=True, exist_ok=True)
    assert np.max(np.abs(out)) < .95
    write(dest, SR, (out*32767).round().astype('<i2'))
    print(dest, 'peak dBFS', round(20*np.log10(np.max(np.abs(out))), 2),
          'RMS dBFS', round(10*np.log10(np.mean(out*out)), 2))


if __name__ == '__main__':
    score()
    finish()
