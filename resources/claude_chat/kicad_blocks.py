"""Turn a small circuit description into a KiCad 10 schematic block.

Standard library only, so it runs on the Python that ships with KiCad.

    from kicad_blocks import build
    build(SPEC, "out/regulator.kicad_sch")

SPEC = {
  "name": "regulator",
  "title": "3.3 V regulator",
  "parts": [{"ref": "U1", "lib_id": "Regulator_Linear:AMS1117-3.3", "value": "AMS1117-3.3",
             "footprint": "", "col": 1, "rotation": 0, "mirror": False}],
  "nets": {"+3V3": ["U1.VO", "C2.1"], "GND": ["U1.GND", "C2.2"]},
  "power_nets": [], "pwr_flags": ["+3V3"], "no_connect": ["U1.5"], "notes": "text"
}

Every connection in SPEC["nets"] is made by pin position.  Pins that can be reached with a clean
wire get a wire; all others get a net label or a power symbol, so nothing is joined by accident.
"""
import json
import os
import re
import uuid

SCH_VERSION = 20260306
GRID = 1.27
STUB = 2.54
GROUND = re.compile(r"^(A|D|P|S)?GND\w*$|^VSS\w*$|^Earth\w*$|^0V$", re.I)


class SpecError(Exception):
    """The description cannot be turned into a schematic; the text says how to fix it."""


# ---------------------------------------------------------------- s-expressions
class Q(str):
    """A quoted string, kept distinct from a bare atom."""


_TOK = re.compile(r'\s*(?:(\()|(\))|"((?:[^"\\]|\\.)*)"|([^\s()"]+))', re.S)


def parse(text, pos=0):
    """Parse the one s-expression starting at or after pos."""
    stack, cur = [], None
    while True:
        m = _TOK.match(text, pos)
        if not m:
            raise ValueError("unbalanced s-expression")
        pos = m.end()
        if m.group(1):
            if cur is not None:
                stack.append(cur)
            cur = []
        elif m.group(2):
            if not stack:
                return cur
            stack[-1].append(cur)
            cur = stack.pop()
        elif m.group(3) is not None:
            cur.append(Q(re.sub(r"\\(.)", lambda e: {"n": "\n", "t": "\t"}.get(e[1], e[1]),
                                m.group(3), flags=re.S)))
        else:
            cur.append(m.group(4))


def quote(s):
    s = str(s).replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\r", "")
    return f'"{s}"'


def dump(node, depth=0):
    if isinstance(node, Q):
        return quote(node)
    if not isinstance(node, list):
        return num(node) if isinstance(node, (int, float)) else str(node)
    if all(not isinstance(c, list) for c in node):
        return "(" + " ".join(dump(c) for c in node) + ")"
    pad = "\n" + "\t" * (depth + 1)
    out = "("
    for i, c in enumerate(node):
        out += (pad if isinstance(c, list) else (" " if i else "")) + dump(c, depth + 1)
    return out + "\n" + "\t" * depth + ")"


def num(v):
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def child(node, key):
    return next((c for c in node if isinstance(c, list) and c and c[0] == key), None)


def children(node, key):
    return [c for c in node if isinstance(c, list) and c and c[0] == key]


def uid():
    return Q(uuid.uuid4())


# ---------------------------------------------------------------- symbol libraries
_SYM_START = re.compile(r'^(?:\t|  )\(symbol "((?:[^"\\]|\\.)*)"', re.M)


class Libraries:
    """KiCad symbol libraries, either packed (X.kicad_sym) or as folders (X.kicad_symdir)."""

    def __init__(self, dirs, project_dir=None, cache_dir=None):
        self.paths, self._text, self._sym = {}, {}, {}
        self.cache_dir = cache_dir
        for d in dirs:
            if d and os.path.isdir(d):
                for f in sorted(os.listdir(d)):
                    base, ext = os.path.splitext(f)
                    if ext in (".kicad_sym", ".kicad_symdir"):
                        self.paths.setdefault(base, os.path.join(d, f))
        if project_dir:
            self._project_table(project_dir)
        if not self.paths:
            raise SpecError("No KiCad symbol libraries were found in: " + ", ".join(map(str, dirs)))

    def _project_table(self, project_dir):
        table = os.path.join(project_dir, "sym-lib-table")
        if not os.path.isfile(table):
            return
        with open(table, encoding="utf-8") as f:
            root = parse(f.read())
        for lib in children(root, "lib"):
            name, uri = child(lib, "name"), child(lib, "uri")
            if name and uri:
                path = uri[1].replace("${KIPRJMOD}", project_dir)
                if "${" not in path and os.path.exists(path):
                    self.paths[str(name[1])] = path

    def _files(self, lib):
        path = self.paths.get(lib)
        if not path:
            raise SpecError(f"Symbol library '{lib}' does not exist. Use search_symbols.")
        if os.path.isdir(path):
            return [os.path.join(path, f) for f in sorted(os.listdir(path)) if f.endswith(".kicad_sym")]
        return [path]

    def _raw(self, lib, name):
        files = self._files(lib)
        direct = os.path.join(self.paths[lib], name.replace("/", "{slash}") + ".kicad_sym")
        if os.path.isfile(direct):
            files = [direct] + files
        for path in files:
            if path not in self._text:
                with open(path, encoding="utf-8") as f:
                    self._text[path] = f.read()
            text = self._text[path]
            for m in _SYM_START.finditer(text):
                if m[1] == name:
                    return parse(text, m.start())
        raise SpecError(f"Symbol '{lib}:{name}' does not exist. Use search_symbols.")

    def symbol(self, lib_id):
        """The symbol with inheritance flattened, as a schematic stores it."""
        if lib_id in self._sym:
            return self._sym[lib_id]
        if ":" not in lib_id:
            raise SpecError(f"lib_id '{lib_id}' must look like Library:Symbol.")
        lib, name = lib_id.split(":", 1)
        sym = self._raw(lib, name)
        ext = child(sym, "extends")
        if ext:
            parent = self.symbol(f"{lib}:{ext[1]}")
            old = str(ext[1])
            own = {p[1]: p for p in children(sym, "property")}
            merged = ["symbol", Q(name)]
            for c in parent[2:]:
                if c[0] == "property":
                    merged.append(own.pop(c[1], c))
                elif c[0] == "symbol":
                    if own:
                        merged += own.values()
                        own = {}
                    merged.append(["symbol", Q(name + c[1][len(old):])] + c[2:])
                else:
                    merged.append(child(sym, c[0]) or c)
            sym = merged
        self._sym[lib_id] = sym
        return sym

    def index(self):
        """[lib_id, description, keywords] for every symbol, cached between runs."""
        stamp = [[k, p, os.path.getmtime(p)] for k, p in sorted(self.paths.items())]
        cache = self.cache_dir and os.path.join(self.cache_dir, "symbol_index.json")
        if cache and os.path.isfile(cache):
            try:
                with open(cache, encoding="utf-8") as f:
                    data = json.load(f)
                if data["stamp"] == stamp:
                    return data["index"]
            except (ValueError, KeyError, OSError):
                pass
        prop = re.compile(r'\(property "(Description|ki_keywords)" "((?:[^"\\]|\\.)*)"')
        index = []
        for lib in self.paths:
            for path in self._files(lib):
                with open(path, encoding="utf-8") as f:
                    text = f.read()
                starts = list(_SYM_START.finditer(text))
                for i, m in enumerate(starts):
                    end = starts[i + 1].start() if i + 1 < len(starts) else len(text)
                    props = dict(prop.findall(text, m.end(), end))
                    index.append([f"{lib}:{m[1]}", props.get("Description", ""), props.get("ki_keywords", "")])
        if cache:
            os.makedirs(self.cache_dir, exist_ok=True)
            tmp = f"{cache}.{os.getpid()}"
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump({"stamp": stamp, "index": index}, f)
            os.replace(tmp, cache)
        return index

    def search(self, query, limit=15):
        words = [w for w in re.split(r"[\s,:]+", query.lower()) if w]
        hits = []
        for lib_id, desc, keys in self.index():
            name = lib_id.split(":", 1)[1].lower()
            hay = f"{lib_id} {desc} {keys}".lower()
            found = [w for w in words if w in hay]
            if found:
                score = 10 * len(found) + sum(5 * (w == name) + 3 * (w in name) for w in found)
                hits.append((-score, len(name), lib_id, desc))
        return [{"lib_id": h[2], "description": h[3]} for h in sorted(hits)[:limit]]


def expand_number(number):
    """Stacked pin notation: '[1-3,5]' is pins 1, 2, 3 and 5."""
    if not (number.startswith("[") and number.endswith("]")):
        return [number]
    out = []
    for part in number[1:-1].split(","):
        m = re.fullmatch(r"\s*([A-Za-z]*)(\d+)-([A-Za-z]*)(\d+)\s*", part)
        if m and m[1] == m[3]:
            out += [f"{m[1]}{i}" for i in range(int(m[2]), int(m[4]) + 1)]
        else:
            out.append(part.strip())
    return out


def units(sym):
    """{unit: {"pins": [...], "pts": [...]}}, in library coordinates with y pointing down."""
    name, table, common = sym[1], {}, {"pins": [], "pts": []}
    for sub in children(sym, "symbol"):
        unit, style = (int(v) for v in sub[1][len(name) + 1:].split("_")[-2:])
        if style > 1:
            continue
        slot = common if unit == 0 else table.setdefault(unit, {"pins": [], "pts": []})
        for it in sub[2:]:
            if not isinstance(it, list):
                continue
            if it[0] == "pin":
                at = child(it, "at")
                x, y, ang = float(at[1]), -float(at[2]), int(float(at[3]))
                # "at" is the connection point; the angle points from it towards the body.
                inward = {0: (1, 0), 90: (0, -1), 180: (-1, 0), 270: (0, 1)}[ang % 360]
                length = float(child(it, "length")[1])
                slot["pins"].append({"number": str(child(it, "number")[1]), "name": str(child(it, "name")[1]),
                                     "type": it[1], "x": x, "y": y, "out": (-inward[0], -inward[1])})
                slot["pts"] += [(x, y), (x + inward[0] * length, y + inward[1] * length)]
            elif it[0] == "circle":
                c, r = child(it, "center"), float(child(it, "radius")[1])
                slot["pts"] += [(float(c[1]) - r, -float(c[2]) - r), (float(c[1]) + r, -float(c[2]) + r)]
            else:
                src = child(it, "pts")
                points = children(src, "xy") if src else [p for k in ("start", "mid", "end") for p in children(it, k)]
                slot["pts"] += [(float(p[1]), -float(p[2])) for p in points]
    if not table:
        table[1] = {"pins": [], "pts": []}
    return {u: {"pins": common["pins"] + t["pins"], "pts": common["pts"] + t["pts"]} for u, t in sorted(table.items())}


def describe(libs, lib_id):
    """What a designer has to know about a symbol: its pins, unit by unit."""
    sym = libs.symbol(lib_id)
    props = {p[1]: str(p[2]) for p in children(sym, "property")}
    side = {(-1, 0): "left", (1, 0): "right", (0, -1): "top", (0, 1): "bottom"}
    return {"lib_id": lib_id, "description": props.get("Description", ""), "footprint": props.get("Footprint", ""),
            "datasheet": props.get("Datasheet", ""),
            "units": {u: [{"number": p["number"], "name": p["name"], "type": p["type"], "side": side[p["out"]]}
                          for p in t["pins"]] for u, t in units(sym).items()}}


# ---------------------------------------------------------------- placement and wiring
def turn(x, y, rot, mirror):
    x, y = {0: (x, y), 90: (y, -x), 180: (-x, -y), 270: (-y, x)}[rot]
    return (-x, y) if mirror else (x, y)


def snap(v):
    return round(round(v / GRID) * GRID, 4)


def key(x, y):
    return round(x, 2), round(y, 2)


class Block:
    def __init__(self, spec, libs):
        self.spec, self.libs = spec, libs
        self.items, self.used, self.warnings = [], {}, []
        self.boxes, self.wires, self.points = [], [], {}
        self.root = str(uuid.uuid4())
        self.npwr = 0
        self._load_parts()
        self._load_nets()

    # -- reading the description
    def _load_parts(self):
        self.insts, self.byref = [], {}
        parts = self.spec.get("parts")
        if not isinstance(parts, list) or not parts:
            raise SpecError("'parts' must be a list with at least one part.")
        for i, p in enumerate(parts):
            for need in ("ref", "lib_id"):
                if not isinstance(p.get(need), str) or not p[need]:
                    raise SpecError(f"Part number {i + 1} has no '{need}'.")
            ref = p["ref"]
            if not re.fullmatch(r"#?[A-Za-z_]+\d+", ref):
                raise SpecError(f"Reference '{ref}' must be letters then a number, such as R1.")
            if ref in self.byref:
                raise SpecError(f"Reference '{ref}' is used twice. List a multi-unit part once.")
            rot = p.get("rotation", 0)
            if rot not in (0, 90, 180, 270):
                raise SpecError(f"{ref}: rotation must be 0, 90, 180 or 270.")
            mirror = bool(p.get("mirror"))
            if mirror and rot:
                raise SpecError(f"{ref}: use either mirror or rotation, not both.")
            sym = self.libs.symbol(p["lib_id"])
            self.used[p["lib_id"]] = sym
            self.byref[ref] = []
            for unit, t in units(sym).items():
                pins = []
                for q in t["pins"]:
                    x, y = turn(q["x"], q["y"], rot, mirror)
                    pins.append(dict(q, x=x, y=y, out=turn(*q["out"], rot, mirror)))
                pts = [turn(x, y, rot, mirror) for x, y in t["pts"]] or [(0, 0)]
                inst = {"ref": ref, "part": p, "unit": unit, "pins": pins, "rot": rot, "mirror": mirror,
                        "sym": sym, "col": p.get("col", 0),
                        "box": (min(x for x, _ in pts), min(y for _, y in pts),
                                max(x for x, _ in pts), max(y for _, y in pts))}
                if not isinstance(inst["col"], int):
                    raise SpecError(f"{ref}: col must be a whole number.")
                self.insts.append(inst)
                self.byref[ref].append(inst)

    def find(self, name):
        ref, _, pin = name.partition(".")
        if ref not in self.byref:
            raise SpecError(f"'{name}': there is no part '{ref}'.")
        allpins = [(i, p) for i in self.byref[ref] for p in i["pins"]]
        hit = [q for q in allpins if pin in expand_number(q[1]["number"]) or pin == q[1]["number"]]
        hit = hit or [q for q in allpins if pin and pin == q[1]["name"]]
        if not hit:
            have = ", ".join(f"{p['number']}={p['name']}" for _, p in allpins)
            raise SpecError(f"'{name}': {ref} has no such pin. Its pins are: {have}")
        return hit

    def _load_nets(self):
        nets = self.spec.get("nets")
        if not isinstance(nets, dict) or not nets:
            raise SpecError("'nets' must map each net name to its pins.")
        self.nets, owner = {}, {}
        for net, names in nets.items():
            if not net.strip() or not isinstance(names, list):
                raise SpecError(f"Net '{net}' needs a name and a list of pins.")
            self.nets[net] = []
            for name in names:
                for inst, pin in self.find(str(name)):
                    if owner.get(id(pin), net) != net:
                        raise SpecError(f"'{name}' is on two nets: {owner[id(pin)]} and {net}.")
                    if id(pin) not in owner:
                        self.nets[net].append((inst, pin))
                    owner[id(pin)] = net
        self.nc = []
        for name in self.spec.get("no_connect", []):
            for inst, pin in self.find(str(name)):
                if id(pin) in owner:
                    raise SpecError(f"'{name}' is both on net {owner[id(pin)]} and in no_connect.")
                self.nc.append((inst, pin))
        for flag in self.spec.get("pwr_flags", []):
            if flag not in self.nets:
                raise SpecError(f"pwr_flags names '{flag}', which is not a net.")
        self.owner = owner

    def is_power(self, net):
        return net in self.spec.get("power_nets", []) or bool(GROUND.match(net)) or \
            (net != "PWR_FLAG" and "power" in self.libs.paths and self._has_power(net))

    def _has_power(self, net):
        try:
            self.libs.symbol(f"power:{net}")
            return True
        except SpecError:
            return False

    # -- layout: each column is a centred stack, so parts cannot overlap
    def place(self):
        longest = max((len(n) for n in self.nets), default=4)
        margin = max(7.62, 1.1 * longest + STUB + 2.54)
        cols = {}
        for i in self.insts:
            cols.setdefault(i["col"], []).append(i)
        x = 0
        for c in sorted(cols):
            stack = cols[c]
            left = max(-i["box"][0] for i in stack)
            right = max(i["box"][2] for i in stack)
            pad = {}
            for i in stack:
                up = any(p["out"] == (0, -1) for p in i["pins"])
                down = any(p["out"] == (0, 1) for p in i["pins"])
                # A label on a vertical pin is written along the pin, so it needs the same room.
                pad[id(i)] = (margin if up else 5.08, margin if down else 5.08)
            height = sum(i["box"][3] - i["box"][1] + sum(pad[id(i)]) for i in stack)
            y = -height / 2
            for i in stack:
                y += pad[id(i)][0]
                i["x"], i["y"] = snap(x + left + margin), snap(y - i["box"][1])
                y += i["box"][3] - i["box"][1] + pad[id(i)][1]
            x += left + right + 2 * margin
        for i in self.insts:
            b = i["box"]
            self.boxes.append((i["x"] + b[0], i["y"] + b[1], i["x"] + b[2], i["y"] + b[3]))
            for p in i["pins"]:
                p["px"], p["py"] = i["x"] + p["x"], i["y"] + p["y"]
                k = key(p["px"], p["py"])
                net = self.owner.get(id(p))
                if net and self.points.get(k, net) != net:
                    raise SpecError(f"{i['ref']} pins on nets {net} and {self.points[k]} share one position.")
                if net or k not in self.points:
                    self.points[k] = net or self.points.get(k)

    # -- drawing
    def wire(self, a, b):
        self.wires.append((a, b))
        self.items.append(["wire", ["pts", ["xy", a[0], a[1]], ["xy", b[0], b[1]]],
                           ["stroke", ["width", 0], ["type", "default"]], ["uuid", uid()]])

    def power(self, net, x, y, out, flag=False):
        lib_id = "power:PWR_FLAG" if flag else f"power:{net}"
        ground = bool(GROUND.match(net)) and not flag
        if not flag and not self._has_power(net):
            lib_id = "power:GND" if ground else "power:VCC"
        sym = self.used[lib_id] = self.libs.symbol(lib_id)
        u = units(sym)[1]
        # Turn the symbol so that it continues outwards from the pin.
        tip = max(u["pts"], key=lambda p: abs(p[0]) + abs(p[1]))
        body = (0, 1) if tip[1] > 0 else (0, -1)
        rot = next(r for r in (0, 90, 180, 270) if turn(*body, r, False) == tuple(out))
        self.npwr += 1
        reach = 5.08
        ref = f"#FLG{self.npwr:03d}" if flag else f"#PWR{self.npwr:03d}"
        self._symbol(lib_id, sym, x, y, rot, False, 1, ref, "PWR_FLAG" if flag else net, "", u["pins"],
                     value_at=(x + out[0] * reach, y + out[1] * reach), hide_ref=True,
                     justify={(1, 0): "left", (-1, 0): "right"}.get(tuple(out)))

    def _symbol(self, lib_id, sym, x, y, rot, mirror, unit, ref, value, footprint, pins, value_at, ref_at=None,
                hide_ref=False, justify=None, extra=None):
        # Text turns with its symbol, so counter-turn it to stay horizontal.
        angle = 90 if rot in (90, 270) else 0

        def prop(name, text, at, hide, just=None):
            eff = ["effects", ["font", ["size", 1.27, 1.27]]]
            if just:
                # Justification is stored before the symbol's own turn is applied.
                if rot == 180 or (mirror and rot == 0) or rot == 270:
                    just = {"left": "right", "right": "left"}[just]
                eff.append(["justify", just])
            node = ["property", Q(name), Q(text), ["at", at[0], at[1], angle]]
            if hide:
                node.append(["hide", "yes"])
            return node + [eff]

        props = {p[1]: p for p in children(sym, "property")}
        node = ["symbol", ["lib_id", Q(lib_id)], ["at", x, y, rot]]
        if mirror:
            node.append(["mirror", "y"])
        node += [["unit", unit], ["body_style", 1], ["exclude_from_sim", "no"], ["in_bom", "yes"],
                 ["on_board", "yes"], ["dnp", "no"], ["uuid", uid()],
                 prop("Reference", ref, ref_at or value_at, hide_ref, justify),
                 prop("Value", value, value_at, False, justify),
                 prop("Footprint", footprint, (x, y), True),
                 prop("Datasheet", props["Datasheet"][2] if "Datasheet" in props else "", (x, y), True),
                 prop("Description", props["Description"][2] if "Description" in props else "", (x, y), True)]
        for name, text in (extra or {}).items():
            node.append(prop(str(name), str(text), (x, y), True))
        for p in pins:
            node.append(["pin", Q(p["number"]), ["uuid", uid()]])
        node.append(["instances", ["project", Q(""), ["path", Q("/" + self.root),
                                                     ["reference", Q(ref)], ["unit", unit]]]])
        self.items.append(node)

    def label(self, net, x, y, out):
        ang, just = {(1, 0): (0, "left"), (-1, 0): (180, "right"), (0, -1): (90, "left"), (0, 1): (270, "right")}[out]
        self.items.append(["label", Q(net), ["at", x, y, ang],
                           ["effects", ["font", ["size", 1.27, 1.27]], ["justify", just, "bottom"]], ["uuid", uid()]])

    def stub(self, pin):
        a = (snap4(pin["px"]), snap4(pin["py"]))
        b = (snap4(pin["px"] + pin["out"][0] * STUB), snap4(pin["py"] + pin["out"][1] * STUB))
        return a, b

    # -- wire routing
    def _free(self, path, net, ends):
        """True when a path touches nothing except the two pins it joins."""
        for a, b in zip(path, path[1:]):
            x0, x1 = sorted((a[0], b[0]))
            y0, y1 = sorted((a[1], b[1]))
            for bx in self.boxes:
                if x1 > bx[0] + .01 and x0 < bx[2] - .01 and y1 > bx[1] + .01 and y0 < bx[3] - .01:
                    return False
            for (px, py) in self.points:
                if (px, py) not in ends and x0 - .05 <= px <= x1 + .05 and y0 - .05 <= py <= y1 + .05:
                    return False
            for c, d in self.wires:
                u0, u1 = sorted((c[0], d[0]))
                v0, v1 = sorted((c[1], d[1]))
                if x1 < u0 - .05 or x0 > u1 + .05 or y1 < v0 - .05 or y0 > v1 + .05:
                    continue
                shared = {key(*a), key(*b)} & {key(*c), key(*d)} & ends
                if shared and not self._overlap(a, b, c, d):
                    continue
                # Only a clean crossing, clear of all four ends, is allowed.
                across = (x0 == x1) != (u0 == u1)
                if not across or not (u0 + .05 < x0 < u1 - .05 and y0 + .05 < v0 < y1 - .05
                                      or x0 + .05 < u0 < x1 - .05 and v0 + .05 < y0 < v1 - .05):
                    return False
        return True

    @staticmethod
    def _overlap(a, b, c, d):
        for i in (0, 1):
            if abs(a[i] - b[i]) < .01 and abs(c[i] - d[i]) < .01 and abs(a[i] - c[i]) < .01:
                j = 1 - i
                return min(max(a[j], b[j]), max(c[j], d[j])) - max(min(a[j], b[j]), min(c[j], d[j])) > .01
        return False

    def route(self, p, q, net):
        a, b = key(p["px"], p["py"]), key(q["px"], q["py"])
        if a == b:
            return True
        reach = abs(a[0] - b[0]) + abs(a[1] - b[1])
        if reach > 63.5:
            return False
        options = []
        if a[0] == b[0] or a[1] == b[1]:
            options.append([a, b])
        options += [[a, (b[0], a[1]), b], [a, (a[0], b[1]), b]]
        steps = [k * STUB for k in range(1, 12)]
        for s in steps:
            for base, sign in ((a, 1), (a, -1), (b, 1), (b, -1)):
                m = snap4(base[0] + sign * s)
                options.append([a, (m, a[1]), (m, b[1]), b])
                m = snap4(base[1] + sign * s)
                options.append([a, (a[0], m), (b[0], m), b])
        best = None
        for path in options:
            path = [path[0]] + [n for l, n in zip(path, path[1:]) if n != l]
            size = sum(abs(u[0] - v[0]) + abs(u[1] - v[1]) for u, v in zip(path, path[1:])) + 2 * len(path)
            if size > 2 * reach + 20 or best and size >= best[0]:
                continue
            first = (path[1][0] - a[0], path[1][1] - a[1])
            last = (path[-2][0] - b[0], path[-2][1] - b[1])
            # Leave each pin away from its part.
            if any(f[0] * o[0] + f[1] * o[1] < 0 for f, o in ((first, p["out"]), (last, q["out"]))):
                continue
            if self._free(path, net, {a, b}):
                best = (size, path)
        if not best:
            return False
        for u, v in zip(best[1], best[1][1:]):
            self.wire(u, v)
        return True

    def connect(self):
        power = {n: self.is_power(n) for n in self.nets}
        for net, pins in self.nets.items():
            if not power[net]:
                continue
            for at, (_, pin) in self._positions(pins).items():
                a, b = self.stub(pin)
                self.wire(a, b)
                self.points[key(*b)] = net
                self.power(net, *b, pin["out"])
                w = 1.1 * len(net) + 5.08
                ox, oy = pin["out"]
                self.boxes.append((min(b[0], b[0] + ox * w) - abs(oy) * 1.1 * len(net) / 2 - .6,
                                   min(b[1], b[1] + oy * 6) - .6 * abs(ox),
                                   max(b[0], b[0] + ox * w) + abs(oy) * 1.1 * len(net) / 2 + .6,
                                   max(b[1], b[1] + oy * 6) + .6 * abs(ox)))
        # Short signal nets first: they are the ones a reader expects to see as wires.
        todo = sorted((n for n in self.nets if not power[n]), key=lambda n: self._span(self.nets[n]))
        groups = {}
        for net in todo:
            spots = list(self._positions(self.nets[net]).values())
            cluster = {id(p): {id(p)} for _, p in spots}
            pairs = sorted(((abs(p["px"] - q["px"]) + abs(p["py"] - q["py"]), i, j)
                            for i, (_, p) in enumerate(spots) for j, (_, q) in enumerate(spots) if i < j))
            count = {}
            if len(spots) <= 6:
                for _, i, j in pairs:
                    p, q = spots[i][1], spots[j][1]
                    if id(q) in cluster[id(p)] or not self.route(p, q, net):
                        continue
                    both = cluster[id(p)] | cluster[id(q)]
                    for k in both:
                        cluster[k] = both
                    for e in (p, q):
                        count[key(e["px"], e["py"])] = count.get(key(e["px"], e["py"]), 0) + 1
            for (x, y), n in count.items():
                if n > 1:
                    self.items.append(["junction", ["at", x, y], ["diameter", 0], ["color", 0, 0, 0, 0], ["uuid", uid()]])
            groups[net] = (spots, cluster, count)
        for net, (spots, cluster, count) in groups.items():
            sets = {frozenset(s) for s in cluster.values()}
            lone = len(self.nets[net]) < 2
            if len(sets) < 2 and not lone and net not in self.spec.get("labels", []):
                continue
            for s in sets:
                # Label the pin of each group that has nothing on it yet, if there is one.
                pin = min((p for _, p in spots if id(p) in s), key=lambda p: count.get(key(p["px"], p["py"]), 0))
                a, b = self.stub(pin)
                if count.get(key(*a)) or not self._free([a, b], net, {key(*a)}):
                    self.label(net, *a, pin["out"])
                else:
                    self.wire(a, b)
                    self.label(net, *b, pin["out"])

    @staticmethod
    def _positions(pins):
        out = {}
        for inst, p in pins:
            out.setdefault(key(p["px"], p["py"]), (inst, p))
        return out

    @staticmethod
    def _span(pins):
        xs, ys = [p["px"] for _, p in pins] or [0], [p["py"] for _, p in pins] or [0]
        return max(xs) - min(xs) + max(ys) - min(ys)

    def flags(self):
        bottom = max([b[3] for b in self.boxes]) + 12.7
        for n, net in enumerate(self.spec.get("pwr_flags", [])):
            x, y = snap(n * 15.24), snap(bottom)
            if self.is_power(net):
                down = bool(GROUND.match(net))
                self.power(net, x, y, (0, 1) if down else (0, -1))
                self.power(net, snap4(x + 5.08), y, (0, -1) if down else (0, 1), flag=True)
                self.wire((x, y), (snap4(x + 5.08), y))
            else:
                self.power(net, x, y, (0, -1), flag=True)
                self.label(net, x, y, (1, 0))
        return bottom

    def draw(self):
        self.place()
        for i in self.insts:
            p, b = i["part"], i["box"]
            unit = i["unit"]
            vertical = {q["out"] for q in i["pins"]} & {(0, -1), (0, 1)}
            x0, y0, x1 = i["x"] + b[0], i["y"] + b[1], i["x"] + b[2]
            if vertical and len(i["pins"]) <= 3:
                ref_at, val_at, just = (x1 + 1.27, i["y"] - 1.27), (x1 + 1.27, i["y"] + 1.27), "left"
            else:
                ref_at, val_at, just = (x0 + 2.54, y0 - 3.81), (x0 + 2.54, y0 - 1.27), "left"
                if vertical:
                    ref_at, val_at = (x1, y0 - 3.81), (x1, y0 - 1.27)
            sym = i["sym"]
            defaults = {q[1]: str(q[2]) for q in children(sym, "property")}
            self._symbol(p["lib_id"], sym, i["x"], i["y"], i["rot"], i["mirror"], unit, i["ref"],
                         str(p.get("value") or defaults.get("Value", "")),
                         str(p.get("footprint") or defaults.get("Footprint", "")), i["pins"],
                         value_at=val_at, ref_at=ref_at, justify=just, extra=p.get("fields"))
        # Mark unused pins before routing, so that no wire ends on them.
        marked, unlisted = set(), []
        listed = {id(p) for _, p in self.nc}
        for i in self.insts:
            for p in i["pins"]:
                k = key(p["px"], p["py"])
                if self.points.get(k) or k in marked:
                    continue
                if id(p) in listed or p["type"] == "no_connect":
                    marked.add(k)
                    self.items.append(["no_connect", ["at", *k], ["uuid", uid()]])
                else:
                    unlisted.append(f"{i['ref']}.{p['number']}({p['name']})")
        if unlisted:
            self.warnings.append("Pins left open, on no net and not in no_connect: " + ", ".join(unlisted))
        self.connect()
        bottom = self.flags()
        if self.spec.get("notes"):
            self.items.append(["text", Q(self.spec["notes"]), ["exclude_from_sim", "no"], ["at", 0, snap(bottom + 12.7), 0],
                               ["effects", ["font", ["size", 1.27, 1.27]], ["justify", "left", "top"]], ["uuid", uid()]])

    # -- output
    def _shifted(self, dx, dy):
        def move(node):
            if not isinstance(node, list):
                return node
            if node and node[0] in ("at", "xy") and len(node) > 2:
                return [node[0], snap4(node[1] + dx), snap4(node[2] + dy)] + node[3:]
            return [move(c) for c in node]
        return [move(n) for n in self.items]

    def text(self):
        xs = [b[i] for b in self.boxes for i in (0, 2)]
        ys = [b[i] for b in self.boxes for i in (1, 3)]
        w, h = max(xs) - min(xs) + 60, max(ys) - min(ys) + 100
        paper, pw, ph = next((p for p in (("A4", 297, 210), ("A3", 420, 297), ("A2", 594, 420), ("A1", 841, 594))
                              if w <= p[1] and h <= p[2]), ("A0", 1189, 841))
        items = self._shifted(snap((pw - w) / 2 + 30 - min(xs)), snap(30 - min(ys)))
        libs = ["lib_symbols"]
        for lib_id, sym in sorted(self.used.items()):
            libs.append(["symbol", Q(lib_id)] + sym[2:])
        sheet = ["kicad_sch", ["version", SCH_VERSION], ["generator", Q("claude_chat")], ["generator_version", Q("10.0")],
                 ["uuid", Q(self.root)], ["paper", Q(paper)],
                 ["title_block", ["title", Q(self.spec.get("title") or self.spec.get("name") or "")]],
                 libs, *items, ["sheet_instances", ["path", Q("/"), ["page", Q("1")]]], ["embedded_fonts", "no"]]
        # The clipboard form has no header.  Instances are dropped: KiCad annotates as it pastes.
        clip = [libs] + [[c for c in n if not (isinstance(c, list) and c[0] == "instances")]
                         if n[0] == "symbol" else n for n in items]
        return dump(sheet) + "\n", "\n".join(dump(c) for c in clip) + "\n"


def snap4(v):
    return round(v, 4)


def expected_groups(block):
    """{net: {(ref, pin), ...}} that the finished file has to contain."""
    at = {}
    for i in block.insts:
        for p in i["pins"]:
            at.setdefault(key(p["px"], p["py"]), []).append((i["ref"], p["number"]))
    out = {}
    for net, pins in block.nets.items():
        out[net] = {(r, n) for _, p in pins for r, num_ in at[key(p["px"], p["py"])] for n in expand_number(num_)}
    return out


def default_dirs():
    here = os.path.dirname(os.path.abspath(__file__))
    return [os.environ.get("KICAD10_SYMBOL_DIR"), os.path.join(here, "..", "symbols"), "/usr/share/kicad/symbols",
            r"C:\Program Files\KiCad\10.0\share\kicad\symbols"]


def build(spec, out_path, libs=None):
    """Write <out>.kicad_sch and <out>.clip.txt; return (Block, schematic path, clipboard path)."""
    block = Block(spec, libs or Libraries(default_dirs()))
    block.draw()
    sheet, clip = block.text()
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    clip_path = os.path.splitext(out_path)[0] + ".clip.txt"
    for path, text in ((out_path, sheet), (clip_path, clip)):
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    return block, out_path, clip_path
