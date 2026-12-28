"""Original low-poly workshop props. Z=0 is the work surface, in station units."""
from math import cos, sin, hypot, sqrt, tau
from random import Random


def merge(parts):
    verts, norms, tris = [], [], []
    for v, n, t in parts:
        base = len(verts)
        verts.extend(v)
        norms.extend(n)
        tris.extend(tuple(i + base for i in tri) for tri in t)
    return verts, norms, tris


def lathe(x, y, profile, sides=32, *, wood_repeats=0):
    # Walk the outside from foot to lip, then the inside back down to the floor.
    # Separate seams keep a sharp rim. Zero-radius endpoints are centre fans.
    v, n, t, uvs = [], [], [], []
    for (r0,z0),(r1,z1) in zip(profile,profile[1:]):
        dr, dz = r1-r0, z1-z0
        h = hypot(dr,dz)
        start = len(v)
        # Run the grain along the shaft or staves. Duplicate only the
        # closing pair on each wall so the last segment ends at a full turn.
        wrap = bool(wood_repeats and r0 and r1 and dz)
        for j in range(sides + int(wrap)):
            a = tau*(j % sides)/sides
            for r,z in ((r0,z0),(r1,z1)):
                v.append((x+r*cos(a),y+r*sin(a),z))
                n.append((dz*cos(a)/h,dz*sin(a)/h,-dr/h))
                if wood_repeats:
                    uvs.append((z/26, wood_repeats*j/sides) if wrap else (v[-1][0]/26, v[-1][1]/26))
            if j == sides:
                break
            i, k = start+2*j, start+2*(j+1 if wrap else (j+1)%sides)
            if r0:
                t.append((i,k,i+1))
            if r1:
                t.append((k,k+1,i+1))
    return (v, n, t, uvs) if wood_repeats else (v, n, t)


def rod(a,b,r,sides=10):
    def cross(u,v):
        return u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0]
    def unit(u):
        mag=sqrt(sum(p*p for p in u))
        return tuple(p/mag for p in u)
    axis=unit(tuple(q-p for p,q in zip(a,b)))
    x=unit(cross(axis,(0,0,1) if abs(axis[2])<0.9 else (0,1,0)))
    y=cross(axis,x)
    v,n,t=[],[],[]
    for i in range(sides):
        u=tau*i/sides
        normal=tuple(p*cos(u)+q*sin(u) for p,q in zip(x,y))
        for center in (a,b):
            n.append(normal)
            v.append(tuple(p+r*q for p,q in zip(center,normal)))
        j,k=2*i,2*((i+1)%sides)
        t.extend([(j,k,j+1),(k,k+1,j+1)])
    for end,center in enumerate((a,b)):
        index=len(v)
        v.append(center)
        n.append(tuple(p*(2*end-1) for p in axis))
        for i in range(sides):
            j,k=2*i+end,2*((i+1)%sides)+end
            t.append((index,j,k) if end else (index,k,j))
    return v,n,t


def band(x,y,z,r,h,w=0.55):
    return lathe(x,y,[(r-w,z),(r,z),(r,z+h),(r-w,z+h),(r-w,z)])


def casting(rings):
    """Chamfered casting. Each (half width, half length, height) ring is CCW."""
    perimeter = [(1,-.72),(1,.72),(.72,1),(-.72,1),(-1,.72),(-1,-.72),(-.72,-1),(.72,-1)]
    sections = [[(x*w, y*h, z) for x,y in perimeter] for w,h,z in rings]
    v, n, t = [], [], []
    for a, b in zip(sections, sections[1:]):
        for i in range(8):
            j = (i+1) % 8
            dx, dy, _ = [y-x for x,y in zip(a[i],a[j])]
            sx, sy, dz = [y-x for x,y in zip(a[i],b[i])]
            vec = (dy*dz,-dx*dz,dx*sy-dy*sx)
            length = hypot(*vec)
            start = len(v)
            v.extend((a[i],a[j],b[j],b[i]))
            n.extend([tuple(q/length for q in vec)]*4)
            t.extend(((start,start+1,start+2),(start,start+2,start+3)))
    for k, sign in [(0,-1),(-1,1)]:
        start = len(v)
        v.extend(sections[k])
        n.extend([(0,0,sign)]*8)
        for i in range(1,7):
            t.append((start,start+i,start+i+1) if sign>0 else (start,start+i+1,start+i))
    return v,n,t


def quench_bath(geometry):
    """Leave room for the sword tip at Y=28. Keep the grip side close."""
    vertices, normals, tris, *uvs = geometry
    stretch, shift = 1.36, 5.2
    points = [(x, y*stretch+shift, z) for x,y,z in vertices]
    # Inverse transpose for the staves, hoops and water normals.
    unit = []
    for x, y, z in normals:
        y /= stretch
        length = hypot(x, y, z)
        unit.append((x/length, y/length, z/length))
    return (points, unit, tris, *uvs)


def build_smithy(build, box, rivet, horn):
    head = casting([(3.4,3.4,-7),(3.9,3.9,-6.5),(3.9,3.9,-3.7),(3.5,3.5,-2.9),
                    (4.1,4.1,-2),(4.1,4.1,2),(3.2,3.2,3),(3.7,3.7,6.5),(3.2,3.2,7)])
    # The +X striking face is seven units from the handle centre.
    v,n,t = head
    head = ([(z,y,-x) for x,y,z in v],[(z,y,-x) for x,y,z in n],t)
    build("hammer.nif",[
        ("TICHammerHead",head,"metal",{}),
        ("TICHammerHandle",lathe(0,0,[(0,-30.6),(1.7,-30.6),(1.5,-28.6),(1.2,-13),
                                      (1.5,-6),(1.45,4.4),(0,4.4)],12,wood_repeats=1),"wood",{"gloss":8}),
        ("Grip",merge(band(0,0,-28.6+i*1.2,1.63,1.08,.36) for i in range(12)),"clay",{"gloss":6}),
        ("Ferrules",merge([band(0,0,-29.6,1.8,1),band(0,0,-14.6,1.68,.8),band(0,0,-6,1.75,1.7)]),"brass",{}),
    ])
    build("anvil.nif", [
        ("TICAnvilFace",box((-12,-28,-5),(12,28,0)),"metal",{}),
        ("TICAnvilBody",casting([(16,26,-33),(16,26,-30),(13,22,-27),(7.4,13,-23),
                                 (6.8,11,-19),(7.5,14,-14),(10,21,-9),(11.8,27,-5)]),"iron",{}),
        ("TICAnvilBase",casting([(18,27,-40),(18,27,-35),(16.5,26,-33)]),"metal",{}),
        ("TICAnvilStand",casting([(17.25,30,-114),(17.25,30,-56),(17.25,30,-40)]),"wood",{"gloss":5}),
        ("TICAnvilBindings",merge(casting([(17.5,30.4,z),(17.5,30.4,z+1.5)]) for z in (-66,-55,-44)),"iron",{}),
        ("TICAnvilPins",merge(rivet(x,y,-34,-32,1.3,8) for x in (-12,12) for y in (-21,21)),"brass",{}),
        ("TICAnvilHorn",horn(),"metal",{}),
    ])
    bricks=[]
    for row in range(5):
        z=-54+row*12
        for side in (-1,1):
            for i in range(4):
                u=i*14-28
                y=side*24
                bricks.append(box((u+.16,y-3.95,z+.22),(u+13.84,y+3.95,z+11.9)))
            for i in range(3):
                v=i*13.33-20
                bricks.append(box((y-3.95,v+.16,z+.22),(y+3.95,v+13.17,z+11.9)))
    coals=[]
    random=Random(147)
    for i in range(13):
        for j in range(13):
            x,y=3*i-18+random.uniform(-1.2,1.2),3*j-18+random.uniform(-1.2,1.2)
            r=random.uniform(.9,2.25)
            h=random.uniform(.25,.76)
            coals.append(lathe(x,y,[(0,-.7),(r,-.12),(.89*r,.17),(.42*r,h),(0,h+.06)],random.randrange(5,9)))
    build("forge.nif", [
        ("TICForgeStone",merge(bricks + [box((-25,-25,-114),(25,25,-53.6)),box((-28.4,-28.4,-58),(28.4,28.4,-54))]),"stone",{"gloss":3}),
        ("TICCoals",box((-20,-20,-3),(20,20,0)),"coal",
            {"emissive":(.78,.115,.005),"emit_mult":2.2,"gloss":3}),
        ("TICClinker",merge(coals),"iron",{"emissive":(.095,.009,.001),"emit_mult":.9,"gloss":3}),
        ("TICRim",merge(box((x-1,-28.3,4),(x+1,28.3,6.2)) for x in (-27,27)),"iron",{}),
        ("TICStraps",merge(box((x-1.3,-28.3,-53),(x+1.3,-27,6)) for x in (-23,23)),"iron",{}),
        ("TICStuds",merge(rivet(x,y,6,6.65,.75,8) for x in (-27,27) for y in (-23,-8,8,23)),"brass",{}),
    ])


def generate(build, box, rivet, dds, textures, noise):
    def tint(name, rgb, variance=1):
        dds(textures/(name+'.dds'),64,64,
            lambda x,y: tuple(max(0,min(255,c+variance*noise(x,y))) for c in rgb)+(255,))
    tint('brass',(184,116,46))
    tint('iron',(41,47,53))
    tint('linen',(186,155,105))
    tint('herb',(66,101,184))
    tint('mash',(216,165,69))
    tint('clay',(124,54,35))
    glow={'emissive':(1,0.32,0.03),'emit_mult':2.6}
    ruby={'emissive':(.26,.07,.05),'emit_mult':.8,'gloss':54}
    blue={'emissive':(0.08,0.19,0.22)}
    staves = lathe(0, 0, [(0,-114),(17.6,-114),(17.6,-55),(18,-55),
                          (21,4),(19,4),(17,-45),(0,-45)], 20, wood_repeats=5)
    hoops = merge(band(0, 0, z, radius, 2, 1) for z, radius in
                  ((1,21.5),(-40,19.5),(-56,18.4),(-65,18.1)))
    # Extend the 32-sided surface slightly into the 20-sided wooden wall.
    build('trough.nif',[
        ('Staves',quench_bath(staves),'wood',{}),
        ('Hoops',quench_bath(hoops),'iron',{}),
        ('Brine',quench_bath(rivet(0,0,-1,3.45,19.2,32)),'water',blue)])
    build("ripple.nif",[("Ripple",band(0,0,0,1,.014,.055),"water",{"emissive":(.4,.7,.8),"gloss":18})])
    build('spark.nif',[('Scale',lathe(0,0,[(0,-0.8),(0.24,0),(0,0.8)],6),'marker',glow)])
    build('guide.nif',[('Guide',band(0,0,0,1,0.09,0.12),'marker',glow)])
    # Two inward-facing chevrons leave the actual hammer contact unobstructed.
    gap = merge(rod((side*4.3,d*1.15,0), (side*2.15,0,0), .19, 7)
                for side in (-1,1) for d in (-1,1))
    build('gap.nif', [('Gap',gap,'water',{'emissive':(.08,.54,1),'emit_mult':2.1})])
    table=[]
    def part(name, geom, material, options=None):
        table.append((name,geom,material,options or {}))
    part('Planks',merge(box((-37,i*7-23,-4),(37,i*7-16.15,0)) for i in range(7)),'wood')
    part('Feet',merge(box((x-3,y-3,-101),(x+3,y+3,-4)) for x in (-31,31) for y in (-17,20)),'wood')
    part('FootBands',merge(box((x-3.16,y-3.16,-51),(x+3.16,y+3.16,-49)) for x in (-31,31) for y in (-17,20)),'iron')
    part('Crossrail',merge([box((-35,-21,-10),(35,-18,-4)),box((-35,21,-10),(35,24,-4))]),'wood')
    part('Ironwork',merge(box((x-1,-23.1,-4),(x+1,26,0.2)) for x in (-35,35)),'iron')
    part('Studs',merge(rivet(x,y,0,0.6,0.7,8) for x in (-35,35) for y in range(-20,26,7)),'brass')
    part('Board',box((-34,-17,0),(-14,-2,1.5)),'linen')
    part('Mortar',lathe(24,-9,[(0,0),(5,0),(5,1),(8,6),(8,7),(6.5,7),(5,2.5),(0,2.5)]),'stone')
    part('MortarRim',band(24,-9,5.8,8.25,1),'brass')
    part('Brazier',lathe(0,0,[(0,0),(12,0),(13,1.8),(0,1.8)]),'stone')
    part('Embers',merge(rivet(10*cos(i*tau/14),10*sin(i*tau/14),1.8,2.6,1.7,7) for i in range(14)),'coal',glow)
    # A quarter-unit-thick surface starts at Z=3. The bottom casting must
    # enclose its lower edge even on the first frame of a pour.
    part('Cauldron',lathe(0,0,[(0,2),(8,2),(11.35,2.55),(12,4),(13,8),(12,11),(12.5,12),
                               (10.85,12),(10.8,4.5),(8,3),(0,3)],40),'iron')
    part('CauldronLip',merge([band(0,0,11.5,12.9,0.8),band(0,0,4,12.5,0.6)]),'brass')
    part('Handles',merge(rod((i*12,-2,9),(i*12,2,9),1.2) for i in (-1,1)),'brass')
    part('DripStand',merge([rod((-31,13,0),(-31,13,16),0.8),band(-24,13,15,7.4,1),
                            rod((31,13,0),(31,13,15),0.8),rod((31,13,15),(29.65,13,15),0.7)]),'iron')
    # Follow the surface slopes in Scene::Brew. A slight overlap closes
    # the seam between the 32-sided vessel and its 40-sided contents.
    part('Filter',lathe(-24,13,[(1,10),(7,16),(6.41,16),(.47,10)]),'linen')
    part('CopperStill',lathe(24,13,[(0,11),(3,11.5),(5.5,14),(6,16),(5.6,16),(1.86,12),(0,12)]),'brass')
    coil=[(24,13,12),(24,13,10)]
    coil.extend((24+3*sin(i*tau/20),13+3*cos(i*tau/20),10-i*0.08) for i in range(61))
    coil.extend([(24,13,5.2),(24,13,4.5)])
    part('Condenser',merge(rod(a,b,0.48,8) for a,b in zip(coil,coil[1:])),'brass')
    # The visible liquid rises from .55 to 3.35 inside a straight 2.8-unit bore.
    part('Receivers',merge(lathe(x,13,[(0,0),(3,0),(3.2,3.6),(2.8,3.6),(2.8,.48),(0,.48)])
                           for x in (-24,24)),'clay')
    part('CupRims',merge(band(x,13,3.25,3.29,.32) for x in (-24,24)),'brass')
    build('apothecary.nif',table)
    # Every recipe has the same working points. The jug contents, portions,
    # mortar, falling fragments, ladle and finished bottle change as a set.
    for material, rgb in {
        'red_petals': (193, 41, 45), 'briar': (147, 72, 25),
        'thorax': (218, 196, 42), 'antler': (195, 174, 127)
    }.items():
        tint(material, rgb)

    # Readable silhouettes against a dark bench without lighting the cell.
    trim = {'emissive':(.40,.29,.15), 'gloss':48}
    edge = {'emissive':(.32,.33,.35), 'gloss':65}
    build('knife.nif',[('Blade',box((-0.2,-4,0),(0.2,6,3.4)),'metal',edge),
                       ('Haft',rod((0,-4,2.5),(0,-14,2.5),1),'wood',{}),
                       ('Bolster',box((-1,-5,0.6),(1,-4,4)),'brass',trim)])
    build('pestle.nif',[('Pestle',lathe(0,0,[(0,0),(2,0.5),(2.4,2.5),(1.2,6),(1.5,16),(0,16)]),'stone',{}),
                        ('Grip',band(0,0,10,1.7,4),'wood',{}),
                        ('Ferrules',merge(band(0,0,z,1.76,.65) for z in (9.6,13.8)),'brass',trim)])
    ladle = [('Bowl',lathe(0,0,[(0,-1.7),(2,-1),(3,0),(2.5,0),(0,-1.2)]),'brass',trim),
             ('Handle',rod((0,-2,0),(0,-6,17),0.8),'wood',{}),
             ('Endcap',rod((0,-5.63,15.43),(0,-6.05,17.22),1.02),'brass',trim)]
    build('ladle.nif', ladle)

    def batch(prefix, liquid, herb, meal, drink, glint, shine):
        def model(slot, original, parts):
            build((prefix + slot if prefix else original) + '.nif', parts)

        model('base', 'water', [('water',rivet(0,0,-.25,0,10.9,40),liquid,glint)])
        model('infusion', 'infusion', [('infusion',rivet(0,0,-.25,0,10.9,40),drink,shine)])
        model('stream', 'stream', [('Stream',rivet(0,0,-1,0,.04,10),liquid,glint)])
        model('draught', 'draught', [('Draught',rivet(0,0,-1,0,.04,10),drink,shine)])
        model('bubble', 'bubble', [
            ('Bubble',lathe(0,0,[(0,-.5),(.56,-.18),(.54,.18),(0,.46)],9),drink,shine),
            ('Glint',rod((-.19,-.21,.29),(.12,-.22,.38),.09,6),'linen',{'emissive':(.45,.49,.53)})])
        for slot, original, material in [('flakes','leaves',herb),('grain','grain',meal)]:
            particles = merge(rivet(.055*cos(i*4),.055*sin(i*4),-(i+1)/16,-(i+.5)/16,.019,5)
                              for i in range(16))
            model(slot, original, [('Particles',particles,material,{})])
        model('vial', 'vial', [
            ('Bottle',lathe(0,0,[(0,0),(2,0),(2.8,1.5),(2.4,3.6),(1,4.5),(1,6),(0,6)]),drink,shine),
            ('Cork',rivet(0,0,6,6.8,.9),'wood',{}), ('Seal',band(0,0,5.3,1.3,.6),'brass',trim)])
        for i in range(4):
            x = i*3-4.5
            if herb == 'thorax':
                # A single luminous thorax divided into four segments.
                parts = [('Chitin',rod((x-1.38,0,.9),(x+1.38,0,.9),1.24,12),herb,glint),
                         ('Ridge',rod((x-1.45,0,.9),(x-.95,0,.9),1.33,12),'iron',{}),
                         ('Fins',merge(rod((x,side,.9),(x-.85,side*2.8,.25),.28) for side in (-1,1)),'brass',{})]
            else:
                parts = [('Stem',rod((x,-4,0),(x,2,.6),.18),'stamina',{}),
                         ('Heart',rivet(x,2,.8,1.18,.5,8),'mash',{}),
                         ('Petals',merge(rod((x,2,.3),(x+1.26*cos(a+i),2+1.26*sin(a+i),.92),.56,6)
                                         for a in range(6)),herb,{})]
            model('cut'+str(i), 'flower'+str(i), parts)
        model('pieces','petals',[
            ('Petals',merge(rivet(5*cos(i*2.4)*i/20,4*sin(i*2.4)*i/20,0,.4,.7,6) for i in range(1,21)),herb,{})])
        if meal == 'briar':
            # A ridged seed with a spiralling collar of thorns.
            core = lathe(0,0,[(0,0),(2.25,.8),(3.1,2.7),(2.5,4.6),(.85,5.5),(0,5.4)],16)
            thorns = merge(rod((2.6*cos(i),2.6*sin(i),2.6), (4*cos(i+.4),4*sin(i+.4),4.6+.6*sin(4*i)),.36,6)
                           for i in range(12))
            whole = [('Seed',core,'red_petals',{}), ('Thorns',thorns,meal,{}),
                     ('Calyx',band(0,0,3.6,3.1,.5),meal,{})]
        elif meal == 'antler':
            branches = []
            for side in (-1,1):
                def tine(a,b,r):
                    branches.append(rod((a[0]*side,*a[1:]),(b[0]*side,*b[1:]),r))
                tine((1,-3,.9),(2.7,0,2.6),.78)
                tine((2.7,0,2.6),(2,3.7,4.6),.64)
                tine((2.7,0,2.6),(4,1.6,5.8),.43)
                tine((2,3.7,4.6),(3,4,6.6),.37)
                tine((1,-3,.9),(1,-1,5.5),.43)
            whole = [('Tines',merge(branches),meal,{})]
        else:
            kernels = []
            for x in (-3,-1,1,3):
                for i in range(5):
                    y = i*1.18-2.35
                    for side in (-1,1):
                        p = x+y*.19
                        kernels.append(rod((p,y,.6),(p+side*.65,y+.84,1+.13*sin(i+x)),.38,7))
            whole = [('Straw',merge(rod((i-.6,-3.8,.35),(i+.6,3.6,.75),.14) for i in (-3,-1,1,3)),'linen',{}),
                     ('Grain',merge(kernels),meal,{})]
        model('whole','wheat',whole)
        model('ground','flour',[('Flour',lathe(0,0,[(0,0),(5,0),(4,.8),(0,1.5)]),meal,{})])
        jug = [('Jug',lathe(0,0,[(0,-13),(4,-13),(5,-10),(5,-6),(2,-4),(2,0),(1.4,0),(1.4,-4)]),'clay',{}),
               ('Collar',merge([band(0,0,-1,2.3,1),band(0,0,-8,5.2,1)]),'brass',trim),
               ('Source',rivet(0,0,-1,-.5,1.4),liquid,glint)]
        if prefix:
            # One raised band for wine, two for mead, visible when upright in VR.
            bands = [-6.8] if liquid == 'wine' else [-6.8,-9.6]
            jug.append(('Bands',merge(band(0,0,z,5.12,.68) for z in bands),liquid,glint))
        model('jug','jug',jug)
        for slot, old, material in [('dish','herb',herb),('meal','mash',meal)]:
            model(slot, old,[('Cup',lathe(0,0,[(0,-6),(3,-6),(5,0),(4.5,0),(3,-5),(0,-5)]),'wood',{}),
                             ('Contents',rivet(0,0,-2,-.8,4),material,{})])
        model('full','full',ladle+[('Liquid',rivet(0,0,-.5,-.1,2.35),drink,shine)])

    batch('', 'water', 'herb', 'mash', 'elixir', blue, ruby)
    batch('magicka_', 'wine', 'red_petals', 'briar', 'magicka',
          {'emissive':(.22,.02,.06)}, {'emissive':(.07,.16,.26),'emit_mult':.8,'gloss':54})
    batch('stamina_', 'mead', 'thorax', 'antler', 'stamina',
          {'emissive':(.35,.16,.02)}, {'emissive':(.08,.19,.06),'emit_mult':.9,'gloss':54})
