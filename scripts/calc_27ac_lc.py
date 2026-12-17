"""27AC first-pass passive sizing. Python 3, SI units, no third-party modules.

AC voltage is terminal RMS (line-to-line in 3-phase mode). Frozen fundamental
over each carrier. No dead time, magnetic nonlinearity, ESR or feedback model.
"""
from math import acos, cos, pi, sqrt

POWER, ETA, PF = 200.0, 0.90, 0.99
F_LINE, F_SW, BUS = 50.0, 50_000.0, 85.0
L, C_AC, C_DC = 330e-6, 2.2e-6, 4 * 680e-6
VA = POWER / (ETA * PF)


def one_carrier(duty, bus, inductance, capacitance):
    """Centered PWM. Differential ripple goes into the unloaded delta (or UV).

    Center symmetry gives zero initial ripple current relative to cycle average.
    Branch UV current = (i_U - i_V) / number of legs by KCL. Integrate over
    each constant switching state, including voltage extrema inside segments.
    """
    n = len(duty)
    edges = {0.0, 1.0}
    for d in duty:
        if not 0 <= d <= 1:
            raise ValueError("Overmodulation")
        edges.update(((1 - d) / 2, (1 + d) / 2))
    times = sorted(edges)
    i = j = v = 0.0
    i_min = i_max = v_min = v_max = 0.0
    for a, b in zip(times, times[1:]):
        dt = (b - a) / F_SW
        e = [float(abs(a + b - 1) < d) - d for d in duty]
        i += (e[0] - sum(e) / n) * bus / inductance * dt
        i_min, i_max = min(i_min, i), max(i_max, i)
        j_next = j + (e[0] - e[1]) * bus / (n * inductance) * dt
        if j * j_next < 0:
            t_zero = dt * j / (j - j_next)
            v_zero = v + j * t_zero / (2 * capacitance)
            v_min, v_max = min(v_min, v_zero), max(v_max, v_zero)
        v += (j + j_next) * dt / (2 * capacitance)
        v_min, v_max = min(v_min, v), max(v_max, v)
        j = j_next
    assert max(abs(i), abs(j), abs(v)) < 1e-8
    return i_max - i_min, v_max - v_min


def sweep(n, ac, bus, inductance, capacitance, steps=720):
    """Unipolar full bridge or centered SVPWM with equal zero-vector times."""
    peak_i = peak_v = 0.0
    for k in range(steps):
        angle = 2 * pi * k / steps
        if n == 2:
            m = ac * sqrt(2) * cos(angle) / bus
            duty = [(1 + m) / 2, (1 - m) / 2]
        else:
            u = [ac * sqrt(2 / 3) * cos(angle - p * 2 * pi / 3) / bus
                 for p in range(3)]
            offset = (1 - max(u) - min(u)) / 2
            duty = [x + offset for x in u]
        di, dv = one_carrier(duty, bus, inductance, capacitance)
        peak_i, peak_v = max(peak_i, di), max(peak_v, dv)
    return peak_i, peak_v


def link_rms(ac):
    """Single-phase unipolar pulses, sinusoidal current, stiff DC load/source.

    RMS of capacitor bank current from bridge pulses less mean DC current.
    PF modeled entirely by displacement. Excludes inductor ripple.
    """
    m = sqrt(2) * ac / BUS
    rms = VA / ac * sqrt(4 * m * (1 + PF**2) / (3 * pi) - (m * PF)**2 / 2)
    lf = VA / (sqrt(2) * BUS)
    return rms, lf, sqrt(rms**2 - lf**2)


def check_model():
    # Independent numerical quadrature of the DC link current moments.
    count = 3600
    phi = acos(PF)
    for ac in (24, 48):
        second_moment = 0.0
        for k in range(count):
            angle = k * 2 * pi / count
            duty_active = sqrt(2) * ac * abs(cos(angle)) / BUS
            amps = sqrt(2) * VA / ac * cos(angle - phi)
            second_moment += duty_active * amps**2 / count
        numerical = sqrt(second_moment - (VA * PF / BUS)**2)
        assert abs(numerical - link_rms(ac)[0]) < 1e-5
    # Full bridge with two equal series inductors, maximum at duty = 0.5.
    ripple, _ = one_carrier([0.75, 0.25], BUS, L, C_AC)
    assert abs(ripple - BUS / (16 * L * F_SW)) < 1e-9
    # Independent check at a zero crossing of the U phase. There the two
    # active vectors give opposite slopes of magnitude Vdc/(3L).
    d = 48 / (sqrt(2) * 85)
    di, _ = one_carrier([0.5, 0.5 + d, 0.5 - d], 85, L, C_AC)
    assert abs(di - 85 * d / (3 * L * F_SW)) < 1e-8


def main():
    check_model()
    omega = 2 * pi * F_LINE
    print("Apparent power (sizing) VA:", VA)
    print("Single-phase 24 V peak A without switching ripple:", sqrt(2) * VA / 24)
    print("Local bridge C uF for 14 A in 100 ns and 2 V budget:", 14 * 100e-9 / 2 * 1e6)
    c_min = VA / (omega * BUS * (0.05 * BUS))
    print("DC min effective / nominal uF at 5% pp:", c_min * 1e6, c_min / 0.8 * 1e6)
    for c in (C_DC, C_DC * 0.8):
        print("DC uF / 100 Hz Vpp:", c * 1e6, VA / (omega * BUS * c))
    for ac in (24, 36, 48):
        print("AC V / 1ph A / 3ph A / DC ripple (total, LF, HF) A:",
              ac, VA / ac, VA / (sqrt(3) * ac), link_rms(ac))
    for n in (2, 3):
        f0 = 1 / (2 * pi * sqrt(n * L * C_AC))
        print("Legs / f0 Hz / total var at 48 V:", n, f0,
              (1 if n == 2 else 3) * omega * C_AC * 48**2)
        for bus, l, c in ((BUS, L, C_AC), (BUS, 270e-6, 0.9 * C_AC),
                          (100, 270e-6, 0.9 * C_AC)):
            results = [sweep(n, v, bus, l, c) for v in range(24, 49)]
            print("Bus / uH / uF / max App / max Vpp:",
                  bus, l * 1e6, c * 1e6, *map(max, zip(*results)))
            # In this model di scales as 1/L, dv as 1/(LC).
            i_pp, v_pp = map(max, zip(*results))
            print("Min uH at 1 App / min effective uF at 0.5 Vpp for this L:",
                  i_pp * l * 1e6, v_pp / 0.5 * c * 1e6)
    print("Model checks passed")


if __name__ == "__main__":
    main()
