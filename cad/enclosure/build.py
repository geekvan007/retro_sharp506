"""Sharp 506 enclosure. Run with FreeCAD 1.1's bundled python, see README.
All dimensions mm. Helper inputs use x from left, y from rear and z above PCB.
FreeCAD global axes = (x, -y, z), as in the display reference assembly.
"""
from pathlib import Path
import math
import json
import re
import struct
from collections import Counter
from itertools import combinations
import FreeCAD as App
import Part
import Import
import MeshPart

DIR = Path(__file__).resolve().parent
ROOT = DIR.parents[1]
V = App.Vector
Z = V(0, 0, 1)
SEAM, BED, FLOOR = -2.40, -9.4, -7.
DECK, PEAK, WALL = 7.5, 41., 2.4
ANGLE = 33.3
SN, CS = math.sin(math.radians(ANGLE)), math.cos(math.radians(ANGLE))
# Distance from main PCB rear edge / height at top edge of display PCB back.
TOP_Y, TOP_Z = 15.3999134593, 28.4998541690
FACE = 11.5  # Normal distance from back of display PCB to outside of bezel.
LEFT, RIGHT, REAR, FRONT = -3., 148., -3., 183.
PCB_T = 1.20
INSERT_OD, INSERT_LEN = 3.60, 3.
# Heat-set trial pilot for thermoplastics. Cured SLA requires sizing and bonding.
INSERT_D, INSERT_DEPTH = 3.40, 3.60
SHELF = 4.40
SCREW_LEN, HEAD_D = 6., 6.
CB_DEPTH = 6.20
KEY_HALF, SKIRT_MIN = 10., 5.40
PIN_D, SOCKET_D, PIN_TOP = 2., 2.50, 1.80
SIDE_Y = (78., 102.)
EDGE_OVERLAP = 2.40
BOARD_HOLES = [(x, y) for x in (3.048, 141.986) for y in (2.962, 176.952)]
SPINE = [(62.992, y) for y in (72.050, 117.008, 161.966)]
# Re-use exact measured footprint locations from the project.
def mounting_data(text):
    """Only the layout shared by the three mainboards enters the case datum."""
    placements={}
    for fp in re.findall(r'\n\t\(footprint (.+?)\n\t\)',text,re.S):
        ref=re.search(r'\(property "Reference" "([^"]+)',fp)[1]
        if re.fullmatch(r'K\d+|D2|D3|S1|U9|U16|J2',ref):
            a=list(map(float,re.search(r'\(at ([^\)]+)',fp)[1].split()))
            placements[ref]=[round(a[0]-137.5,6),round(a[1]-58.5,6),
                             a[2] if len(a)>2 else 0,fp.split('"')[1]]
    holes=[]
    for via in re.findall(r'\n\t\(via\s+(.*?)\n\t\)',text,re.S):
        d=float(re.search(r'\(drill ([^\)]+)',via)[1])
        if d>2:
            x,y=map(float,re.search(r'\(at ([^\)]+)',via)[1].split()[:2])
            holes.append([round(x-137.5,6),round(y-58.5,6),d])
    edges=[]
    for line in re.findall(r'\n\t\(gr_line\s+(.*?)\n\t\)',text,re.S):
        if 'Edge.Cuts' in line:
            edges.append(sorted([list(map(float,point.split())) for point in
                                 re.findall(r'\((?:start|end) ([^\)]+)',line)]))
    return dict(placements=placements,holes=sorted(holes),edges=sorted(edges))

def common_mainboard():
    base=ROOT/"hw"/"sch"
    data=json.loads((DIR/"v1.2C-mechanical.json").read_text(encoding="utf8"))
    assert len(data["placements"])==46 and len(data["holes"])==22 and len(data["edges"])==4
    for path in (base/"retro_sharp506_v1.1"/"retro_sharp506_v1.1.kicad_pcb",
                 base/"retro_506_mcu"/"retro_506_mcu.kicad_pcb"):
        actual=mounting_data(path.read_text(encoding="utf8"))
        for field,items in actual.items():
            assert items==data[field],f"Recheck {field} on {path.name}"
    for x,y in BOARD_HOLES+SPINE:
        assert [x,y,3.5 if (x,y) in BOARD_HOLES else 2.5] in data["holes"]
    return {k:tuple(v[:2]) for k,v in data["placements"].items()}

def led_refs():
    folder = ROOT / "hw" / "sch" / "retro_sharp506_led"
    txt = next(folder.glob("*.kicad_pcb")).read_text(encoding="utf8")
    ox, oy = 142.75, 129.625
    result = {}
    for fp in re.findall(r'\n\t\(footprint (.+?)\n\t\)', txt, re.S):
        ref = re.search(r'\(property "Reference" "([^"]+)', fp)[1]
        x, y = map(float, re.search(r'\(at ([^\)]+)', fp)[1].split()[:2])
        result[ref] = (x - ox, y - oy)
    return result

MAIN, LED = common_mainboard(), led_refs()
SW, USB = MAIN["S1"][0], MAIN["U9"][0]
KEYS = {k: v for k, v in MAIN.items() if re.fullmatch(r"K\d+", k)}
assert len(KEYS) == 40
# X, throat width, low and high Z. Both ports are closed in the upper.
# Project SS12F23.jpg: 3.0 square lever on 5.5 body, travel 3.5.
USB_W, USB_H = 9., 3.3
USB_FACE = MAIN["U9"][1]-6.30
USB_Z = USB_H/2
# Keep both widths, depth, bevels and the original through hole.
USB_GROW, USB_DEPTH = .60, 1.60  # added height per side, recess depth
USB_OUTER = (13.35,6.40+2*USB_GROW,.80)
USB_STEP = (12.90,6.10+2*USB_GROW,.65)
PLUG_H, TRIAL_W = 6.90, 14.  # width is provisional, not a fit requirement
SLIDER, TRAVEL, SLIDER_Z = 3., 3.5, 2.75
SWEEP = SLIDER+TRAVEL
PORTS = ((SW,SWEEP+.80,SLIDER_Z-1.95,SLIDER_Z+1.95), (USB,USB_W+.90,-.45,USB_H+.45))
LIGHT_ANGLE, LIGHT_D = 22., 1.50


def p(x, y, z):
    return V(x, -y, z)

def box(x0, x1, y0, y1, z0, z1):
    return Part.makeBox(x1-x0, y1-y0, z1-z0, p(x0, y1, z0))

def disc(x, y, r, z0, z1):
    return Part.makeCylinder(r, z1-z0, p(x, y, z0))

def wire(points):
    return Part.makePolygon(points + [points[0]])

def prism(poly, z0, z1):
    return Part.Face(wire([p(x, y, z0) for x, y in poly])).extrude(Z*(z1-z0))

def octagon(x0, x1, y0, y1, c):
    return [(x0+c,y0),(x1-c,y0),(x1,y0+c),(x1,y1-c),
            (x1-c,y1),(x0+c,y1),(x0,y1-c),(x0,y0+c)]

def octbox(x0, x1, y0, y1, z0, z1, c):
    return prism(octagon(x0,x1,y0,y1,c), z0,z1)

def plan(inset):
    return octagon(LEFT+inset, RIGHT-inset, REAR+inset, FRONT-inset, 2.10-(2-math.sqrt(2))*inset)

def skin(rows):
    return Part.makeLoft([wire([p(x,y,z) for x,y in plan(offset)]) for z,offset in rows], True, True)

def slope(body):
    s = body.copy()
    s.rotate(V(), V(1,0,0), ANGLE)
    s.translate(p(0,TOP_Y,TOP_Z))
    return s

def plane_y(z, depth):
    return TOP_Y+(TOP_Z-z)*CS/SN+depth/SN

def plane_z(y, depth):
    return TOP_Z-(y-TOP_Y)*SN/CS+depth/CS

def section(x, inside=False, bevel=0):
    h = PEAK - (WALL if inside else bevel)
    deck = DECK - (WALL if inside else bevel)
    d = FACE - (WALL if inside else bevel)
    end = 53.7 if inside else 55.6
    knee = plane_y(h,d)
    # Flats along the ridge, top of the slope and keyboard chin.
    vals = [(-8,SEAM-3),(-8,h-2.4),(REAR,h-2.4),(REAR+2.4,h),
            (knee-1.1,h),(knee+1.0,plane_z(knee+1.0,d)),
            (end-1.2,plane_z(end-1.2,d)),(end,plane_z(end,d)-1.0),
            (end,deck),(FRONT-1.6,deck),(FRONT,deck-1.6),(188,deck-1.6),(188,SEAM-3)]
    return wire([p(x,y,z) for y,z in vals])

def housing():
    # Ruled loft gives two continuous bevels down the sides.
    outer = Part.makeLoft([section(LEFT,bevel=1.8), section(LEFT+1.8),
                           section(RIGHT-1.8), section(RIGHT,bevel=1.8)], True, True)
    outer = outer.common(prism(plan(0), SEAM, PEAK+2))
    inside = Part.Face(section(LEFT,True)).extrude(V(RIGHT-LEFT,0,0))
    inside = inside.common(prism(plan(WALL), SEAM-1, PEAK+2))
    top = outer.cut(inside)
    # Pockets for the last 1.3 mm of both support toes at the shoulder.
    for x in (-.6,130.9):
        top = top.cut(box(x,x+14.7,52.,55.50,2.,6.7))
    # Tucked base, shallow upper facet, long bevel and a final edge break.
    lower = skin([(BED,1.65),(BED+.48,1.17),(BED+3.85,.12),(BED+4.65,0.),
                  (SEAM-.80,0.),(SEAM-.35,.45),(SEAM,.45)])
    lower = lower.cut(prism(plan(WALL),FLOOR,2.))
    return top.removeSplitter(),lower.removeSplitter()

def keyboard(top):
    banks = []
    for left in (True, False):
        for first in (True,False):
            xy = [(x,y) for x,y in KEYS.values() if (x<62)==left and (y<80)==first]
            xs,ys = zip(*xy)
            q = (min(xs)-KEY_HALF, max(xs)+KEY_HALF, min(ys)-KEY_HALF, max(ys)+KEY_HALF)
            banks.append(q)
            top = top.cut(octbox(*q, SHELF, 9., .62))
    print("Key banks", banks)
    return top

def light_ray(ref, radius, reach=14.):
    x,y = MAIN[ref]
    return Part.makeCylinder(radius,reach,p(x,y,.8),
                             V(0,1,math.tan(math.radians(LIGHT_ANGLE))))

def mouth(x,z,depth,inner,outer):
    # Mill a shallow faceted recess from outside, retaining a smaller throat.
    def section_at(y,w,h,bevel):
        return wire([p(a,y,b) for a,b in octagon(x-w/2,x+w/2,z-h/2,z+h/2,bevel)])
    return Part.makeLoft([section_at(y,*size) for y,size in
                          [(REAR-.5,outer),(REAR,outer),(REAR+depth,inner)]],True,True)

def ports(top):
    for x,w,b,t in PORTS:
        # Both closed apertures retain a solid rail down to the parting line.
        pts=octagon(x-w/2,x+w/2,b,t,.25 if x==SW else .40)
        through=Part.Face(wire([p(xx,REAR-1.,zz) for xx,zz in pts])).extrude(V(0,-4.,0))
        top=top.cut(through)
    for cutter in (mouth(SW,SLIDER_Z,1.25,(7.9,4.5,.32),(11.1,6.6,1.25)),
                   mouth(USB,USB_Z,USB_DEPTH,USB_STEP,USB_OUTER)):
        top=top.cut(cutter)
    for ref in ("D2","D3"):
        top=top.cut(light_ray(ref,LIGHT_D/2))
    return top.removeSplitter()

def glass_seat(top):
    # Opening also exposes the row of symbols and the GRAD/RAD/DEG lamps.
    front = slope(octbox(18.25,126.75,-1.4,30.5,6.5,14.,1.55))
    rebate = slope(octbox(16.25,128.75,-3.4,32.5,10.20,14.,2.6))
    lens = slope(octbox(16.6,128.4,-3.05,32.15,10.2,11.2,2.5))
    return top.cut(front).cut(rebate), lens

def pocket(x,y,d):
    core=disc(x,y,d/2,-.3,INSERT_DEPTH)
    return core.fuse(Part.makeCone(d/2+.18,d/2,.26,p(x,y,-.01)))

def seats(upper, lower):
    for x,y in BOARD_HOLES:
        if y<90:
            # Web to rear wall and roof. Keep clear of SM1 at right.
            upper=upper.fuse(disc(x,y,2.78,0.,39.1))
            upper=upper.fuse(box(x-1.48,x+1.48,-1.3,y,0.,39.1))
            # Tie the lower end of the tall post to the side wall.
            mid=-1.10 if x<70 else 146.10
            upper=upper.fuse(box(min(x,mid),max(x,mid),y-1.4,y+1.4,0.,8.))
        else:
            # Front foot ties into both walls. Diagonal clears the K23 switch.
            # Keyboard machining below limits the shelf under the skirt.
            sign=1 if x<70 else -1
            foot=[(-4.2,-3.2),(.18,-3.2),(3.2,-.18),(3.2,4.2),(-4.2,4.2)]
            upper=upper.fuse(prism([(x+sign*u,y+v) for u,v in foot],0.,5.6))
        upper=upper.cut(pocket(x,y,INSERT_D))
        # Full seat above the counterbore, narrowed to a pad at PCB contact.
        lower=lower.fuse(disc(x,y,4.55,FLOOR-.25,SEAM-.15))
        lower=lower.fuse(disc(x,y,3.12,SEAM-.4,-PCB_T))
        lower=lower.cut(disc(x,y,1.50,BED-.5,.1))
        lower=lower.cut(disc(x,y,HEAD_D/2+.35,BED-.25,BED+CB_DEPTH))
    # Three actual through-board locators, entering blind holes in upper stops.
    for x,y in SPINE:
        lower=lower.fuse(disc(x,y,2.72,FLOOR-.2,-PCB_T))
        pin=disc(x,y,PIN_D/2,-PCB_T-.1,PIN_TOP-.48)
        pin=pin.fuse(Part.makeCone(PIN_D/2,PIN_D/2-.34,.48,p(x,y,PIN_TOP-.48)))
        lower=lower.fuse(pin)
        upper=upper.fuse(octbox(x-1.90,x+1.90,y-2.85,y+2.85,.12,DECK-2.,.5))
        upper=upper.cut(disc(x,y,SOCKET_D/2,0.,PIN_TOP+.50))
        upper=upper.cut(Part.makeCone(SOCKET_D/2+.17,SOCKET_D/2,.32,p(x,y,.11)))
    y0,y1 = SIDE_Y
    for edge,side in ((0.,1.),(145.,-1.)):
        def across(a,b):
            return sorted((edge+side*a,edge+side*b))
        lower=lower.fuse(octbox(*across(-.33,EDGE_OVERLAP),y0,y1,
                                 FLOOR-.15,-PCB_T,.45))
        upper=upper.fuse(octbox(*across(-.95,1.90),y0+2.,y1-2.,
                                 .12,DECK-2.,.45))
    lower=lower.fuse(box(62.05,63.95,72.05,161.966,FLOOR-.1,FLOOR+1.45))
    return upper.removeSplitter(),lower.removeSplitter()

def finish(upper,lower):
    # Integral seven-segment '506' on the horizontal brow.
    marks = []
    for i,active in enumerate(('acdfg','abcdef','acdefg')):
        x, y = 8.+8.8*i, 2.
        for name,y0 in zip("agd",(0,5,10)):
            if name in active:
                marks.append(octbox(x+.68,x+6.32,y+y0,y+y0+1.22,PEAK-.68,PEAK+.5,.39))
        for name,x0,y0 in [('f',0,1.42),('b',5.78,1.42),('e',0,6.42),('c',5.78,6.42)]:
            if name in active:
                marks.append(octbox(x+x0,x+x0+1.22,y+y0,y+y0+3.38,PEAK-.68,PEAK+.5,.37))
    # Parallel diagonal louvres, outside the controls. A solid frame ties
    # their ends together. Three shallow slashes echo the grille.
    for i in range(12):
        x = 43 + 4.8*i
        marks.append(prism([(x,12.8),(x+2.0,12.8),(x+6.4,2.8),(x+4.4,2.8)],37.7,42.))
    for i in range(3):
        x=119.+6.8*i
        marks.append(prism([(x,12.8),(x+3.3,12.8),(x+7.7,2.8),(x+4.4,2.8)],40.3,42))
    # Machined grooves and gauge ticks on the keyboard rails.
    for x,sign in ((-.55,1.),(145.55,-1.)):
        marks.append(octbox(x-.43,x+.43,59.,174.,DECK-.42,DECK+.7,.32))
        for y in (67.,91.,110.,129.,148.,167.):
            xx=x+sign*1.72
            marks.append(octbox(xx-.69,xx+.69,y-.43,y+.43,DECK-.42,DECK+.5,.19))
    # Slim, diagonal recessed ribs on the two end cheeks of the display.
    for x in (1.4,132.8):
        for v in (3.,8.,13.,18.,23.):
            marks.append(slope(prism([(x,v+2),(x+10.8,v-1),(x+10.8,v+.65),(x,v+3.65)],
                                     FACE-.7,FACE+.75)))
    upper=upper.cut(Part.makeCompound(marks))
    return upper.removeSplitter(), lower.removeSplitter()

def build():
    upper,lower=housing()
    upper=ports(upper)
    upper,lens=glass_seat(upper)
    upper,lower=seats(upper,lower)
    upper=keyboard(upper)
    upper,lower=finish(upper,lower)
    return upper,lower,lens

def clear(a, b, label):
    if not a.BoundBox.intersect(b.BoundBox):
        return
    volume = a.common(b).Volume
    if volume > 1e-5:
        raise ValueError(f"{label}: overlap {volume:.6f} mm^3")

def caps(width=18., length=36.5):
    for key,(x,y) in KEYS.items():
        w = length if key=="K4" else width
        h = length if key=="K36" else width
        yield key, (x-w/2,x+w/2,y-h/2,y+h/2)

def validate(up,lo,lens,board):
    assert len(SPINE)==3 and len(BOARD_HOLES)==4
    assert len({(x<70,y<90) for x,y in BOARD_HOLES})==4
    # Confirm four through-bores and no other openings in the lower floor.
    floor = lo.slice(Z,BED+1.)
    assert len(floor)==5
    assert sum(abs(w.Length-math.pi*(HEAD_D+.70))<1e-4 for w in floor)==4
    for x in (0.,145.-EDGE_OVERLAP):
        y0,y1 = SIDE_Y
        pad = box(x+.05,x+EDGE_OVERLAP-.05,y0+.5,y1-.5,-1.3,-1.2)
        assert abs(lo.common(pad).Volume-pad.Volume)<1e-5
        edge = box(x,x+EDGE_OVERLAP,y0,y1,-1.2,0.)
        assert abs(up.distToShape(edge)[0]-.12)<1e-5
        print("Unthreaded edge seat",x,y0,y1)
    # Verify all seven seats against existing holes in the reference PCB.
    for x,y in BOARD_HOLES+SPINE:
        radius=1.75 if (x,y) in BOARD_HOLES else 1.25
        assert any(isinstance(e.Curve,Part.Circle) and
                   (e.Curve.Center-p(x,y,0.)).Length<1e-5 and abs(e.Curve.Radius-radius)<1e-5
                   for e in board[0].Shape.Edges)
        ring=disc(x,y,2.69,-1.27,-1.20).cut(disc(x,y,1.80,-1.3,-1.19))
        assert abs(lo.common(ring).Volume-ring.Volume)<1e-5
    for x,y in SPINE:
        rod=disc(x,y,.65,-PCB_T,PIN_TOP)
        assert abs(lo.common(rod).Volume-rod.Volume)<1e-5
        clear(up,disc(x,y,SOCKET_D/2-.001,0.,PIN_TOP+.49),"receiving hole")
        assert abs(up.distToShape(disc(x,y,.64,0.,PIN_TOP))[0]-.50)<1e-5
    print("PCB seats",BOARD_HOLES,SPINE)
    for name, part in zip(("upper","lower","lens"), (up,lo,lens)):
        assert part.isValid() and len(part.Solids)==1
        print(name, part.BoundBox, round(part.Volume,3))
        for o in board:
            clear(part,o.Shape,name+" vs "+o.Name)
    for a,b in combinations((up,lo,lens),2):
        clear(a,b,"case parts")
    assert abs(lens.distToShape(board[4].Shape)[0]-2.2) < 1e-4
    # Include both switch bodies and the full width of fully depressed skirts.
    closest=100.
    for key,bounds in caps():
        x,y=KEYS[key]
        clear(up,box(x-7.8,x+7.8,y-7.8,y+7.8,0.,7.),"switch "+key)
        swept=box(*bounds,SKIRT_MIN,27.)
        clear(up, swept,"moving cap "+key)
        closest=min(closest,up.distToShape(swept)[0])
    print("minimum swept cap to case distance",round(closest,4))
    assert closest>.90
    for x,y in BOARD_HOLES:
        if y>90:
            assert abs(up.distToShape(disc(x,y,1.65,0.,INSERT_DEPTH-.01))[0]-.01)<1e-5
            assert SHELF-INSERT_DEPTH>=.79 and SKIRT_MIN-SHELF>=.99
    for (k,a),(l,b) in combinations(caps(),2):
        sep=max(b[0]-a[1],a[0]-b[1],b[2]-a[3],a[2]-b[3])
        assert sep>0.99, (k,l,sep)
    # Clearance gauges. These are trial envelopes, not manufacturer models.
    gauges = {
        # Height gauge only. Preserve the original 11.60 mm test span.
        "charge plug": box(USB-5.8,USB+5.8,-24.,REAR+USB_DEPTH,USB_Z-PLUG_H/2,USB_Z+PLUG_H/2),
        "USB shell": box(USB-USB_W/2,USB+USB_W/2,USB_FACE,7.65,0.,USB_H),
        "S1 travel": box(SW-SWEEP/2,SW+SWEEP/2,-3.25,1.89,SLIDER_Z-1.5,SLIDER_Z+1.5),
        "S1 body": box(SW-7.112,SW+7.112,1.78,9.41,0.,5.50),
        "battery holder": box(17.418,95.918,1.694,22.694,0.,21.),
        "USB plug tip":box(USB-4.25,USB+4.25,-3.,0.,.25,3.05),
        "SM1 (union)":box(135.3,139.,1.65,9.45,0.,2.5),
        "BZ1 (MCU)":disc(38.5,31.,6.1,0.,6.5),
    }
    for k in range(1,8):
        x,y = LED["D"+str(k)]
        gauges["D"+str(k)]=slope(box(5.25+x-2.5,5.25+x+2.5,y-1.2,y+1.2,1.,9.))
    for name,o in gauges.items():
        for part in (up,lo,lens):
            clear(part,o,name)
    # A jacket seats on the step. Its metal tip must bridge the remaining gap.
    assert USB_STEP[1] >= PLUG_H+.39
    trial=box(USB-TRIAL_W/2,USB+TRIAL_W/2,-24.,REAR+USB_DEPTH,
              USB_Z-PLUG_H/2,USB_Z+PLUG_H/2)
    print("USB vertical gaps per side (lip, step)",round((USB_OUTER[1]-PLUG_H)/2,3),
          round((USB_STEP[1]-PLUG_H)/2,3),"step to receptacle",round(USB_FACE-REAR-USB_DEPTH,3))
    print("Provisional rectangular jacket",TRIAL_W,PLUG_H,
          "overlap at step (mm^3)",round(up.common(trial).Volume,3))
    for key in ("D2","D3"):
        sight=light_ray(key,.55,21.)
        for part in (up,lo,*gauges.values()):
            clear(part,sight,key+" light path")
        print(key,MAIN[key],"clear light path")
    engage=SCREW_LEN+BED+CB_DEPTH
    print("M2.5 engagement",round(engage,3))
    assert 2.50<=engage<=INSERT_LEN-.10
    for x,y in BOARD_HOLES:
        clear(lo,disc(x,y,HEAD_D/2,BED-6.,BED+CB_DEPTH),"head insertion")
        screw=disc(x,y,1.25,BED+CB_DEPTH,engage)
        head=disc(x,y,HEAD_D/2,BED+CB_DEPTH-2.5,BED+CB_DEPTH)
        for obj in (up,lo,board[0].Shape):
            clear(obj,screw,"screw")
            clear(obj,head,"head")
        clear(up,disc(x,y,INSERT_D/2-.001,0.,INSERT_LEN),"insert pilot")
        # Deliberate interference before setting. Verify solid stock around pilot.
        stock=up.common(disc(x,y,INSERT_OD/2,0.,INSERT_LEN)).Volume
        assert 0.<stock<math.pi*(INSERT_OD**2-INSERT_D**2)*INSERT_LEN/4+.001
        ring=disc(x,y,2.35,.05,2.95).cut(disc(x,y,2.04,0.,3.))
        assert abs(up.common(ring).Volume-ring.Volume)<1e-5
    for x,w,b,t in PORTS:
        # Continuous rail at the outer face plus a full-width inner sill.
        rail=USB_Z-USB_OUTER[1]/2-SEAM if x==USB else .56
        assert rail>=.249
        for y0,y1,z1 in ((REAR,REAR+WALL,SEAM+rail-.01),(-1.35,-.61,b-.01)):
            strip=box(x-w/2,x+w/2,y0,y1,SEAM+.01,z1)
            assert abs(strip.Volume-up.common(strip).Volume)<1e-5
        clear(up,box(x-w/2+.5,x+w/2-.5,REAR-.1,0.,b+.01,t-.01),"port opening")
    return gauges

def insertion(up,board,gauges):
    # Upper shell only, before the lower tray, caps and optional lens are fitted.
    moving={o.Name:o.Shape for o in board}
    moving.update({k:v for k,v in gauges.items() if k not in ("charge plug","USB plug tip")})
    moving["switch bodies"]=Part.makeCompound([box(x-7.8,x+7.8,y-7.8,y+7.8,0.,7.)
                                               for x,y in KEYS.values()])
    moving["indicators"]=Part.makeCompound([box(x-.625,x+.625,y-1.,y+1.,0.,.85)
                                             for x,y in (MAIN["D2"],MAIN["D3"])])
    steps=[(7.5,2.95,z) for z in (-25.,-14.,-8.,-4.,-2.,-.2)]
    steps+=[(7.5,2.95*i/6,-.2) for i in range(5,-1,-1)]
    steps+=[(.5*i,0.,-.2*i/15) for i in range(14,0,-1)]
    for a,dy,dz in steps:
        print("PCB insertion sample",round(a,2),round(dy,3),round(dz,3))
        for name,obj in moving.items():
            q=obj.copy()
            q.rotate(V(),V(1,0,0),a)
            q.translate(p(0,dy,dz))
            clear(up,q,"insertion "+name)
    print("Verified",len(steps),"PCB approach poses plus installed position")

def stl(shape,name):
    mesh = MeshPart.meshFromShape(Shape=shape,LinearDeflection=.032,
                                 AngularDeflection=.14,Relative=False)
    mesh.translate(0.,0.,-mesh.BoundBox.ZMin)
    assert mesh.isSolid() and abs(mesh.Volume-shape.Volume)<shape.Volume*.001
    file = DIR/(name+".stl")
    mesh.write(str(file))
    # Check actual binary STL vertices, including triangle orientation.
    buf = file.read_bytes()
    ntri = struct.unpack_from("<I",buf,80)[0]
    assert ntri*50+84==len(buf)
    edges = Counter()
    for tri in struct.iter_unpack("<12fH",buf[84:]):
        a,b,c=tri[3:6],tri[6:9],tri[9:12]
        assert (V(*b)-V(*a)).cross(V(*c)-V(*a)).Length > 1e-9
        edges.update([(a,b),(b,c),(c,a)])
    assert all(n==1 and edges[(b,a)]==1 for (a,b),n in edges.items()),name
    print(name,ntri,"triangles, watertight")

def keycap(bounds):
    # 5.4 fully down plus 4 mm illustrative travel. Overall cap height 9 mm.
    x0,x1,y0,y1=bounds
    profiles=[]
    for z,s,c in [(7.,.25,1.05),(7.32,0.,1.22),(8.,0.,1.22),
                  (14.93,1.56,1.45),(15.55,1.94,1.34),(15.92,2.5,1.2),(16.,2.95,1.0)]:
        outline=octagon(x0+s,x1-s,y0+s,y1-s,c)
        profiles.append(wire([p(x,y,z+SKIRT_MIN+4.-7.) for x,y in outline]))
    return Part.makeLoft(profiles,True,True)

def export_parts(up,lo,lens,board):
    doc=App.newDocument("Sharp506Case")
    def add(name,label,shape):
        ob=doc.addObject("Part::Feature",name)
        ob.Label=label
        ob.Shape=shape.copy()
        return ob
    parts=[add("Upper","01 Upper - four M2.5 insert pilots",up),
           add("Lower","02 Lower - screw access",lo),
           add("Lens","03 Optional clear lens",lens)]
    refs=[add(o.Name,o.Label,o.Shape) for o in board]
    refs[0].Label="Main PCB - common mechanical reference, 1.20 mm"
    key_objects = [keycap(bounds) for _,bounds in caps()]
    add("Keycaps","40 keycaps - 9 mm, illustrative rest height",Part.makeCompound(key_objects))
    switches = [box(x-7.8,x+7.8,y-7.8,y+7.8,0.,7.) for x,y in KEYS.values()]
    add("Keys","40 switches - simplified",Part.makeCompound(switches))
    lights=Part.makeCompound([box(x-.625,x+.625,y-1.,y+1.,0.,.85)
                              for x,y in (MAIN["D2"],MAIN["D3"])])
    add("Status","D2 D3 - charge indicators (reference)",lights)
    fasteners=[]
    for x,y in BOARD_HOLES:
        fasteners.append(disc(x,y,1.25,BED+CB_DEPTH,BED+CB_DEPTH+SCREW_LEN).fuse(
                        disc(x,y,HEAD_D/2,BED+CB_DEPTH-2.5,BED+CB_DEPTH)))
    add("Fasteners","4 x PWM2.5 x 6 x 6 - reference",Part.makeCompound(fasteners))
    controls=[box(USB-USB_W/2,USB+USB_W/2,USB_FACE,7.65,0.,USB_H),
              box(SW-6.45,SW+6.45,1.784,8.684,0.,5.5),
              box(SW-3.25,SW-.25,-3.216,1.784,SLIDER_Z-1.5,SLIDER_Z+1.5)]
    add("Controls","S1 and U9 - indicative Z",Part.makeCompound(controls))
    # Nominal OD of the installed brass displaces material in the pilot.
    inserts=[disc(x,y,INSERT_OD/2,0.,INSERT_LEN).cut(disc(x,y,1.25,-.1,INSERT_LEN+.1))
             for x,y in BOARD_HOLES]
    add("Brass","4 x M2.5 OD 3.6 - reference before setting",Part.makeCompound(inserts))
    doc.recompute()
    fc=DIR/"enclosure-usb69.FCStd"
    import tempfile
    with tempfile.TemporaryDirectory(dir=DIR) as td:
        dest=Path(td)/fc.name
        doc.saveAs(str(dest))
        dest.replace(fc)
    step=DIR/"enclosure.step"
    Import.export(parts,str(step))
    readback=Part.read(str(step))
    assert readback.isValid() and len(readback.Solids)==3
    for part in parts:
        assert any(abs(s.Volume-part.Shape.Volume)<.01 and
                   (s.CenterOfMass-part.Shape.Solids[0].CenterOfMass).Length<1e-4
                   for s in readback.Solids)
    App.closeDocument(doc.Name)
    chk=App.openDocument(str(fc))
    assert len(chk.Objects)==15 and all(o.Shape.isValid() for o in chk.Objects)
    App.closeDocument(chk.Name)
    stl(up,"upper")
    stl(lo,"lower")
    flat=octbox(0.,111.8,0.,35.2,0.,1.,2.50)
    assert abs(flat.Volume-lens.Volume)<1e-5
    stl(flat,"lens-optional")
    # Resin process gauge. Read from the clipped corner towards the square end.
    sample=prism([(0,2.5),(2.5,0),(48,0),(48,10),(0,10)],0.,5.)
    for i in range(5):
        bore=pocket(0.,0.,INSERT_D+(i-2)*.10)
        bore.rotate(V(),V(1,0,0),180.)
        bore.translate(p(5.+i*9.5,5.,5.))
        sample=sample.cut(bore)
    stl(sample,"insert-gauge")
    # Coupons preserve the corner registration and local clearances of the shells.
    for label,clip in (("rear",box(95.,149.,-4.,9.,-10.,9.)),
                       ("left",box(-4.,25.,155.,184.,-10.,9.)),
                       ("right",box(120.,149.,135.,184.,-10.,9.))):
        for half,part in (("upper",up),("lower",lo)):
            coupon=part.common(clip).removeSplitter()
            assert coupon.isValid() and len(coupon.Solids)==1
            stl(coupon,"fit-"+label+"-"+half)
    # Single closed millimetre polyline for a clear sheet.
    pts=octagon(0.,111.8,0.,35.2,2.50)
    dxf="0 SECTION 2 HEADER 9 $ACADVER 1 AC1015 9 $INSUNITS 70 4 0 ENDSEC "
    dxf+="0 SECTION 2 ENTITIES 0 LWPOLYLINE 100 AcDbEntity 8 0 100 AcDbPolyline 90 8 70 1 "
    dxf+="".join(f"10 {x:.2f} 20 {y:.2f} " for x,y in pts)+"0 ENDSEC 0 EOF"
    (DIR/"lens-optional.dxf").write_text(dxf.replace(" ","\n")+"\n",encoding="ascii")

if __name__=="__main__":
    up,lo,lens=build()
    ref=App.openDocument(str(DIR.parent/"assembly"/"sharp506-display.FCStd"))
    components=[ref.getObject(k) for k in ("Main","LED","Left","Right","U1","U2")]
    gauges=validate(up,lo,lens,components)
    print("Verified reference parts, screw stack and clearance gauges")
    export_parts(up,lo,lens,components)
    import sys
    if "--motion" in sys.argv:
        insertion(up,components,gauges)
    App.closeDocument(ref.Name)

