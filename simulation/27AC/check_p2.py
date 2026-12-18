"""用嘉立创导出网表复核 27AC P2 名义门限和组合逻辑。仅离线计算，要求 Python 3.9+。"""
import csv
from itertools import product
from pathlib import Path

HERE = Path(__file__).resolve().parent


def read_net():
    with (HERE / "results/p2_net.csv").open(encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))
    pins = {r["Reference"]: {j: r[f"pin{j}"] for j in range(1, 18) if r[f"pin{j}"]}
            for r in rows}
    assert len(rows) == len(pins) == 224 and sum(map(len, pins.values())) == 808
    resistors = {}
    for row in rows:
        if row["Reference"].startswith("R"):
            value = row["Value"].removesuffix("Ω")
            scale = {"m": .001, "k": 1e3, "M": 1e6}.get(value[-1], 1)
            resistors[int(row["Reference"][1:])] = float(value if scale == 1 else value[:-1]) * scale
    return pins, resistors


def divider(pins, resistors, indices, jumper, pin):
    """按跳帽合并节点。基准视为理想源，比较器、运放输入和 OVLO 视为高阻。"""
    selected = pins[jumper][pin] if pin else None
    common = pins[jumper][2]
    alias = {common: selected} if selected else {}
    fixed = {"VREF": 2.5, "PV-": 0}
    edges = []
    for i in indices:
        a, b = (alias.get(p, p) for p in pins[f"R{i}"].values())
        edges.append((a, b, 1 / resistors[i]))
    nodes = sorted({x for a, b, _ in edges for x in (a, b)} - fixed.keys())
    matrix = [[0.] * (len(nodes) + 1) for _ in nodes]
    for a, b, g in edges:
        for x, y in [(a, b), (b, a)]:
            if x in fixed:
                continue
            row = matrix[nodes.index(x)]
            row[nodes.index(x)] += g
            if y in fixed:
                row[-1] += g * fixed[y]
            else:
                row[nodes.index(y)] -= g
    for i, row in enumerate(matrix):
        factor = row[i]
        assert factor > 0, nodes[i]
        row[:] = [x / factor for x in row]
        for j, other in enumerate(matrix):
            if j != i:
                other[:] = [x - other[i] * y for x, y in zip(other, row)]
    voltage = dict(fixed, **{n: row[-1] for n, row in zip(nodes, matrix)})
    if selected:
        voltage[common] = voltage[selected]
    return voltage


def check_interfaces(p):
    expected = {
        "J6": "VIN_F PV-",
        "J7": "AC_U DU AC_V DV AC_W DW 5P MD_I 5P MD_B 5P MD_3",
        "J9": "GND CTRL_OK PRE_OK INV_BUF TH_BUF RUN_BUF TRIP REQ",
        "U7": "+5V DUMP GND GND 12F DR_ON DR_OFF DK-",
        "U25": "PERMIT NO_TRIP ARM +5V REQ N_REQ GND NO_TRIP TRIP +5V N_REQ +5V RST_N +5V",
        "U26": "NO_SEEN TRIP RST_N NC NC NC NC GND GND GND GND NC SHOT T_CX T_RC +5V",
        "U36": "FIRE_EN +5V RUN +5V NC NO_SEEN GND NC NC +5V GND GND RST_N +5V",
        "U40": "VIN_F VIN_F VF NC EF_OFF VF EF_IN OV_IN NC NC TG_F TG_UP TS_F BST_F SNS_N VIN_F PV-",
        "R400": "VIN_F SEN_L", "R405": "SEN_L SNS_N", "D15": "VF NC BST_F",
        "Q8": "G8 SEN_L TS_F", "Q9": "G9 DC+ TS_F", "Q7": "GDUMP RD_LOW DK-",
        "R411": "DK+ RD_LOW", "R412": "DK+ RD_LOW",
        "U14": "DC_OK SDC DREF PV- S12 VREF AUX_OK 5P",
        "U32": "RAW_OK OV_IN RAW_REF PV- SDC RD_REF BUS_OK 5P",
        "U38": "DC_SEL RDMIN DREF PV- OV_IN IN_MIN RAW_UP 5P",
    }
    for i, (x, y) in enumerate(("UV", "VW", "WU")):
        expected[f"D{7+2*i}"] = f"DK+ D{x}"
        expected[f"D{8+2*i}"] = f"D{x} DK-"
        expected[f"TV{i+1}"] = f"D{x} D{y}"
        expected[f"R{489+i}"] = f"KD_{x} DIS_{x}"
        expected[f"U{11+i}"] = f"{x}{y}A {x}_L {y}_H PV- {x}_H {y}_L {x}{y}B 5P"
    for ref, order in expected.items():
        assert p[ref] == dict(enumerate(order.split(), 1)), ref


def check_ranges(p, r):
    ac = [*range(448, 459), *range(472, 477)]
    dc = [464, 465, 469, 470, 471, *range(510, 522)]
    assert all(p["J8"][i] == "HSEL" and p["J10"][i] == "DREF" for i in range(2, 15, 2))
    assert divider(p, r, ac, "J8", 0)["HSEL"] == 0
    assert divider(p, r, dc, "J10", 0)["DREF"] == 0
    gain = (r[430] + r[431]) / r[432]
    assert all((r[i] + r[i+1]) / r[i+2] == gain for i in range(430, 448, 3))
    for j, rms in enumerate((6, 12, 14, 24, 36, 48)):
        v = divider(p, r, ac, "J8", 2*j+1)
        peak = gain * (v["HSEL"] - v["LREF"])
        assert v["WIN_L"] < v["HSEL"] < v["WIN_H"]
        assert 1.14 < peak / rms / 2**.5 < 1.16
        print(f"J8   {rms:2} Vrms  {peak:6.2f} Vpk")
    src = sum(r[i] for i in range(401, 405)) / r[404]
    bus = (r[461] + r[462] + r[463]) / r[463]
    for j, volts in enumerate((12, 24, 36, 48, 60, 72, 85)):
        v = divider(p, r, dc, "J10", 2*j+1)
        lo, hi = src*v["IN_MIN"], src*v["RAW_REF"]
        low, high = bus*v["RD_REF"], bus*v["DREF"]
        assert v["RDMIN"] < v["DREF"]
        assert lo < volts < hi < high < 100 and low < volts
        print(f"J10  {volts:2} V     J6 {lo:5.2f}..{hi:5.2f} V   J1 {low:5.2f}..{high:5.2f} V")


def logic(p):
    # 引脚顺序按器件确认，门之间的实际网络名来自 CSV。
    gates = []

    def add(chip, truth, mappings):
        wires = p[f"U{chip}"]
        for *inputs, output in mappings:
            if wires[output] != "NC":
                gates.append((wires[output], truth, [wires[i] for i in inputs]))

    quad = [(1, 2, 3), (4, 5, 6), (9, 10, 8), (12, 13, 11)]
    for chip in (20, 21, 28):
        add(chip, all, quad)
    for chip in (22, 27, 31):
        add(chip, any, quad)
    for chip in (23, 33):
        add(chip, lambda x: x[0] != x[1], quad)
    for chip in (24, 29, 34, 39):
        add(chip, all, [(1, 2, 4, 5, 6), (9, 10, 12, 13, 8)])
    for chip in (30, 37):
        add(chip, lambda x: not x[0], [(1, 2), (3, 4), (5, 6), (9, 8), (11, 10), (13, 12)])
    add(18, all, [(3, 14), (4, 13), (5, 12), (6, 11)])
    add(35, all, [(3, 6), (7, 2)])
    good = ("UVA UVB VWA VWB WUA WUB DC_SEL PG_5P WIN_LO WIN_HI "
            "AUX_OK DC_OK BUS_OK RAW_OK RAW_UP PRE_OK CTRL_OK RST_N").split()
    normal = dict.fromkeys(good + ["+5V", "5P", "T_WAIT", "REQ"], 1)
    normal.update(dict.fromkeys(["GND", "PV-", "F_BAD", "EF_OFF", "ARM_N", "SHOT",
                                 "REQ_U", "REQ_V", "REQ_W"], 0))
    order, pending = [], gates.copy()
    known = set(normal) | {"MD_I", "MD_B", "MD_3"}
    while pending:
        gate = next(g for g in pending if set(g[2]) <= known)
        assert gate[0] not in known
        known.add(gate[0])
        order.append(gate)
        pending.remove(gate)

    def evaluate(code, **changes):
        v = dict(normal, **changes)
        v.update(zip(("MD_I", "MD_B", "MD_3"), code))
        for out, fn, nets in order:
            v[out] = fn([v[n] for n in nets])
        return v

    cases = 0
    for mode in product([0, 1], repeat=3):
        inv, _, three = mode
        valid = sum(mode) % 2
        faults = [None] + good + ["EF_OFF", "F_BAD"]
        for fault, requests in product(faults, product([0, 1], repeat=3)):
            changes = dict(zip(("REQ_U", "REQ_V", "REQ_W"), requests))
            if fault:
                changes[fault] = 1 - normal[fault]
            v = evaluate(mode, **changes)
            block = {"PG_5P", "AUX_OK", "DC_OK", "DC_SEL", "CTRL_OK", "RST_N"}
            if inv:
                block.update("PRE_OK RAW_UP RAW_OK BUS_OK WIN_LO WIN_HI UVA UVB EF_OFF F_BAD".split())
                if three:
                    block.update("VWA VWB WUA WUB".split())
            run = valid and fault not in block
            assert v["RUN_BUF"] == v["RUN"] == run, (mode, fault)
            for i, leg in enumerate("UVW"):
                assert v["KD_"+leg] == (not run or requests[i] or (i == 2 and not three))
            cases += 1
        if valid:
            wait = evaluate(mode, T_WAIT=0, EF_OFF=1)
            assert wait["PERMIT"] and not wait["RUN"]
            lost = evaluate(mode, REQ=0, SHOT=1)
            assert lost["DUMP"] == inv and not lost["EF_IN"] and not lost["RUN"]
            assert evaluate(mode, REQ=0, SHOT=1, F_BAD=1)["DUMP"] == 0
            assert evaluate(mode, REQ=0, SHOT=1, RST_N=0)["DUMP"] == 0
            assert evaluate(mode)["EF_IN"] == inv
    print(f"{cases} mode / fault / phase cases passed. Static gates only.")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without -O to enable verification.")
    nets, ohms = read_net()
    check_interfaces(nets)
    check_ranges(nets, ohms)
    logic(nets)
