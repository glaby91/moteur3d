#!/usr/bin/env python3
"""Independent CPU reference for LT instancing and conservative update selection.

This is a synthetic algorithm check. It does not execute WARP, D3D11 or HLSL.
Run with Python 3, optionally passing --report PATH.
"""
import argparse
import json
import math
import random
import statistics
import time
from pathlib import Path

EPS = 1e-8
INF = 1e20


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def mul(a, s):
    return tuple(x * s for x in a)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])


def unit(a):
    n = math.sqrt(dot(a, a))
    return mul(a, 1/n) if n else (0., 1., 0.)


def bounds(points):
    pts = list(points)
    return (tuple(min(p[k] for p in pts) for k in range(3)),
            tuple(max(p[k] for p in pts) for k in range(3)))


def union(boxes):
    return bounds(p for box in boxes for p in box)


def center(box):
    return mul(add(*box), .5)


def hit_box(box, o, d, limit, pad=0.):
    near, far = 0., limit
    for lo, hi, x, v in zip(box[0], box[1], o, d):
        lo -= pad
        hi += pad
        if abs(v) < 1e-20:
            if x < lo or x > hi:
                return False
        else:
            a, b = (lo-x)/v, (hi-x)/v
            near, far = max(near, min(a, b)), min(far, max(a, b))
            if far < near:
                return False
    return True


def hit_tri(tri, o, d, limit=INF, det_scale=1., min_t=.015):
    a, b, c = tri
    e1, e2 = sub(b, a), sub(c, a)
    p = cross(d, e2)
    det = dot(e1, p)
    if abs(det)*det_scale < EPS:
        return None
    inv = 1/det
    t0 = sub(o, a)
    u = dot(t0, p)*inv
    if u < 0 or u > 1:
        return None
    q = cross(t0, e1)
    v = dot(d, q)*inv
    if v < 0 or u+v > 1:
        return None
    t = dot(e2, q)*inv
    return (t, u, v) if min_t < t < limit else None


class Tree:
    def __init__(self, boxes):
        self.nodes = []
        self.leaves = {}
        self.boxes = boxes
        self.build(list(range(len(boxes))), -1)

    def build(self, ids, parent):
        idx = len(self.nodes)
        box = union(self.boxes[i] for i in ids)
        self.nodes.append([box, parent, (), ()])
        if len(ids) <= 4:
            self.nodes[idx][3] = tuple(ids)
            for i in ids:
                self.leaves[i] = idx
        else:
            axis = max(range(3), key=lambda k: box[1][k]-box[0][k])
            ids.sort(key=lambda i: (center(self.boxes[i])[axis], i))
            m = len(ids)//2
            self.nodes[idx][2] = (self.build(ids[:m], idx), self.build(ids[m:], idx))
        return idx

    def refit(self, changed):
        dirty = set()
        for i in changed:
            n = self.leaves[i]
            while n != -1:
                dirty.add(n)
                n = self.nodes[n][1]
        for n in sorted(dirty, reverse=True):
            box, parent, children, ids = self.nodes[n]
            self.nodes[n][0] = union(self.nodes[c][0] for c in children) if children else union(self.boxes[i] for i in ids)
        return len(dirty)

    def visit(self, o, d, limit, counters):
        stack = [0]
        while stack:
            n = self.nodes[stack.pop()]
            counters['nodes'] += 1
            if not hit_box(n[0], o, d, limit()):
                continue
            if n[2]:
                stack.extend(n[2])
            else:
                yield from n[3]


def transpose(m):
    return tuple(zip(*m))


def mv(m, v):
    return tuple(dot(row, v) for row in m)


def invert(m):
    (a,b,c),(d,e,f),(g,h,i) = m
    det = a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g)
    if abs(det) < 1e-12:
        raise ValueError('singular transform')
    inv = ((e*i-f*h,c*h-b*i,b*f-c*e),
           (f*g-d*i,a*i-c*g,c*d-a*f),
           (d*h-e*g,b*g-a*h,a*e-b*d))
    return tuple(mul(row, 1/det) for row in inv), abs(det)


class Instance:
    def __init__(self, matrix, translation, mesh_box):
        self.mesh_box = mesh_box
        self.set(matrix, translation)

    def set(self, matrix, translation):
        self.m, self.p = matrix, translation
        self.inv, self.det = invert(matrix)
        corners = [(x,y,z) for x in (self.mesh_box[0][0],self.mesh_box[1][0])
                   for y in (self.mesh_box[0][1],self.mesh_box[1][1])
                   for z in (self.mesh_box[0][2],self.mesh_box[1][2])]
        self.box = bounds(self.point(p) for p in corners)

    def point(self, p):
        return add(mv(self.m, p), self.p)

    def ray(self, o, d):
        return mv(self.inv, sub(o, self.p)), mv(self.inv, d)


def transform(angle, scales):
    c, s = math.cos(angle), math.sin(angle)
    return ((c*scales[0],0.,s*scales[2]), (0.,scales[1],0.), (-s*scales[0],0.,c*scales[2]))


def make_mesh():
    tris = []
    def p(x, z):
        return (x*.5-2., .20*math.sin(x*.7)*math.cos(z*.4), z*.5-2.)
    for z in range(8):
        for x in range(8):
            a,b,c,d = p(x,z),p(x+1,z),p(x+1,z+1),p(x,z+1)
            tris.extend(((a,c,b),(a,d,c)))
    return tris


def counters():
    return dict(nodes=0, triangles=0, instance_visits=0)


class InstancedScene:
    def __init__(self):
        self.mesh = make_mesh()
        mesh_boxes = [bounds(t) for t in self.mesh]
        self.mesh_box = union(mesh_boxes)
        self.blas = Tree(mesh_boxes)
        self.instances = []
        for j in range(6):
            for i in range(6):
                n = j*6+i
                scales = ((-1 if n%7 == 0 else 1)*(.65+.13*(n%7)), .7+.11*(n%6), .6+.14*(n%5))
                self.instances.append(Instance(transform(n*.43, scales), (i*12., .3*(n%3), j*12.), self.mesh_box))
        self.static = [((-8.,-.6,-8.),(72.,-.6,72.),(72.,-.6,-8.)),
                       ((-8.,-.6,-8.),(-8.,-.6,72.),(72.,-.6,72.))]
        self.static_tree = Tree([bounds(t) for t in self.static])
        self.top_boxes = [i.box for i in self.instances]
        self.top = Tree(self.top_boxes)

    def world(self):
        return [tuple(i.point(p) for p in t) for i in self.instances for t in self.mesh] + self.static

    def move(self):
        moved = [0, 7, 18, 35]
        for n in moved:
            i = self.instances[n]
            i.set(transform(.23+n*.3, (-1.2, 1.3, .7)), add(i.p, (2.4,1.1,-1.7)))
            self.top_boxes[n] = i.box
        return self.top.refit(moved)

    def trace(self, o, d, max_t=INF, source=-1, any_hit=False, stats=None):
        stats = stats if stats is not None else counters()
        best, limit = None, max_t
        static_base = len(self.instances)*len(self.mesh)
        def accept(t, id):
            nonlocal best, limit
            if t:
                best = (id, *t)
                limit = t[0]
                return any_hit
            return False
        for n in self.static_tree.visit(o,d,lambda:limit,stats):
            id = static_base+n
            if id == source:
                continue
            stats['triangles'] += 1
            if accept(hit_tri(self.static[n],o,d,limit,min_t=.015 if any_hit else .20),id):
                return best
        for n in self.top.visit(o,d,lambda:limit,stats):
            stats['instance_visits'] += 1
            inst = self.instances[n]
            ro, rd = inst.ray(o,d)
            for k in self.blas.visit(ro,rd,lambda:limit,stats):
                id = n*len(self.mesh)+k
                if id == source:
                    continue
                stats['triangles'] += 1
                if accept(hit_tri(self.mesh[k],ro,rd,limit,inst.det,.015 if any_hit else .20),id):
                    return best
        return best


def brute(tris, o, d, max_t=INF, source=-1, any_hit=False, stats=None):
    best, limit = None, max_t
    for id, tri in enumerate(tris):
        if id == source:
            continue
        if stats is not None:
            stats['triangles'] += 1
        h = hit_tri(tri,o,d,limit,min_t=.015 if any_hit else .20)
        if h:
            best, limit = (id,*h), h[0]
            if any_hit:
                return best
    return best


def trace_tree(tris, tree, o, d, max_t=INF, source=-1, any_hit=False, stats=None):
    stats = stats if stats is not None else counters()
    best, limit = None, max_t
    for id in tree.visit(o,d,lambda:limit,stats):
        if id == source:
            continue
        stats['triangles'] += 1
        h = hit_tri(tris[id],o,d,limit,min_t=.015 if any_hit else .20)
        if h:
            best, limit = (id,*h), h[0]
            if any_hit:
                return best
    return best


def measure_queries(scene, world, world_tree, queries):
    # Same queries and counters for both Python implementations. This measures
    # interpreter overhead as well as traversal, and is not a GPU prediction.
    samples = {'world_bvh': [], 'instanced': []}
    checksums = {}
    for repeat in range(5):
        order = ('world_bvh','instanced') if repeat%2 == 0 else ('instanced','world_bvh')
        for mode in order:
            stats = counters()
            start = time.perf_counter()
            count = 0
            for o,d,limit,source,shadow in queries:
                h = (trace_tree(world,world_tree,o,d,limit,source,shadow,stats)
                     if mode == 'world_bvh' else scene.trace(o,d,limit,source,shadow,stats))
                count += bool(h)
            samples[mode].append((time.perf_counter()-start)*1000)
            checksums[mode] = count
    assert checksums['world_bvh'] == checksums['instanced']
    return {mode:round(statistics.median(values),3) for mode,values in samples.items()}


def check_trace():
    rng = random.Random(18035)
    scene = InstancedScene()
    phases = []
    blas_id = id(scene.blas)
    world = scene.world()
    world_boxes = [bounds(t) for t in world]
    world_tree = Tree(world_boxes)
    for phase in range(2):
        touched = scene.move() if phase else 0
        assert id(scene.blas) == blas_id
        world_touched = 0
        if phase:
            world = scene.world()
            moved_ids = [i*len(scene.mesh)+k for i in (0,7,18,35) for k in range(len(scene.mesh))]
            for k in moved_ids:
                world_boxes[k] = bounds(world[k])
            world_touched = world_tree.refit(moved_ids)
        ref_stats, fast_stats, world_stats = counters(), counters(), counters()
        closest, shadows, hits = 0, 0, 0
        queries = []
        for n in range(500):
            if n%5:
                tri_id = rng.randrange(len(world)-len(scene.static))
                tri = world[tri_id]
                p = add(add(mul(tri[0],.21),mul(tri[1],.32)),mul(tri[2],.47))
                normal = unit(cross(sub(tri[1],tri[0]),sub(tri[2],tri[0])))
                o = add(p, mul(normal, rng.uniform(.25,15.)))
                d = unit(sub(p,o))
            else:
                o = (rng.uniform(-8,70),rng.uniform(1,18),rng.uniform(-8,70))
                d = unit((rng.uniform(-1,1),rng.uniform(-1,.1),rng.uniform(-1,1)))
            source = rng.randrange(len(world)) if n%11 == 0 else -1
            limit = rng.uniform(.2,20) if n%3 == 0 else INF
            shadow = n%2 == 0
            queries.append((o,d,limit,source,shadow))
            ref = brute(world,o,d,limit,source,shadow,ref_stats)
            fast = scene.trace(o,d,limit,source,shadow,fast_stats)
            baseline = trace_tree(world,world_tree,o,d,limit,source,shadow,world_stats)
            assert bool(ref) == bool(baseline), ('world BVH mismatch',phase,n)
            if ref and not shadow:
                assert abs(ref[1]-baseline[1]) < 1e-7*max(1.,ref[1]), ('world BVH distance',phase,n)
            if shadow:
                assert bool(ref) == bool(fast), ('shadow mismatch',phase,n,ref,fast)
                shadows += 1
            else:
                assert bool(ref) == bool(fast), ('hit mismatch',phase,n,ref,fast)
                if ref:
                    assert abs(ref[1]-fast[1]) < 1e-7*max(1.,ref[1]), ('distance',phase,n,ref,fast)
                    # Adjacent triangles at shared edges can have equal distance.
                    if ref[0] == fast[0]:
                        assert max(abs(ref[k]-fast[k]) for k in (2,3)) < 1e-6
                    hits += 1
                closest += 1
        for inst in scene.instances:
            n = unit((.2,1.,-.3))
            nw = unit(mv(transpose(inst.inv), n))
            tangent = mv(inst.m, cross(n,(1.,0.,0.)))
            assert abs(dot(nw,tangent)) < 1e-10
        timings = measure_queries(scene,world,world_tree,queries)
        phases.append(dict(phase='refit' if phase else 'initial', rays=500, closest=closest,
                           shadows=shadows, closest_hits=hits, tlas_nodes_refit=touched,
                           world_bvh_nodes_refit=world_touched,
                           brute_force_triangle_tests=ref_stats['triangles'],
                           world_bvh_triangle_tests=world_stats['triangles'],
                           instanced_triangle_tests=fast_stats['triangles'],
                           world_bvh_node_tests=world_stats['nodes'],
                           instanced_node_tests=fast_stats['nodes'], instance_visits=fast_stats['instance_visits'],
                           python_query_median_ms_5_runs=timings,
                           triangle_test_reduction_vs_world_bvh_pct=round(100*(1-fast_stats['triangles']/world_stats['triangles']),2)))
    return dict(prototype_triangles=len(scene.mesh), instances=len(scene.instances),
                expanded_triangles=len(world), blas_nodes=len(scene.blas.nodes),
                tlas_nodes=len(scene.top.nodes), phases=phases)


def floor_mesh():
    tris = []
    for z in range(16):
        for x in range(16):
            a,b,c,d = (x,0.,z),(x+1,0.,z),(x+1,0.,z+1),(x,0.,z+1)
            tris.extend(((a,c,b),(a,d,c)))
    return tris


def panel(x):
    # An opaque moving panel, two faces, above the floor.
    a,b,c,d = (x,.2,3.),(x,3.8,3.),(x,3.8,7.),(x,.2,7.)
    return [(a,b,c),(a,c,d)]


def direct(tris, lights, tree):
    result = []
    for id,t in enumerate(tris):
        p = mul(add(add(t[0],t[1]),t[2]),1/3)
        n = unit(cross(sub(t[1],t[0]),sub(t[2],t[0])))
        total = 0.
        for pos, radius in lights:
            dv = sub(pos,p)
            dist = math.sqrt(dot(dv,dv))
            if not 1e-4 < dist < radius:
                continue
            d = mul(dv,1/dist)
            ndl = max(0.,dot(n,d))
            if not ndl:
                continue
            o, lim = add(p,mul(n,.018)), max(.001,dist-.035)
            blocked = any(k != id and hit_tri(tris[k],o,d,lim) for k in tree.visit(o,d,lambda:lim,counters()))
            if not blocked:
                total += (1-dist/radius)**2*ndl*.27
        result.append(total)
    return result


def group_data(tris, size):
    return [bounds(p for t in tris[i:i+size] for p in t) for i in range(0,len(tris),size)]


def may_light(box, light):
    pos, radius = light
    d2 = sum(max(0.,lo-p,p-hi)**2 for lo,hi,p in zip(box[0],box[1],pos))
    scale = max(1.,*(abs(v) for p in box for v in p),*(abs(v) for v in pos))
    return d2 <= (max(.05,radius)+1e-5*(scale+max(.05,radius))+1e-6)**2


def probe_rays(id, origin, span):
    cell = (id%12,(id//12)%5,id//60)
    p = tuple(origin[k]+(cell[k]+.5)*span[k]/(12,5,12)[k] for k in range(3))
    rotation = ((id*747796405+2891336453)&0xffffffff)/2**32
    dirs = []
    for sample in range(6):
        y = 1-2*(sample+.5)/6
        r = math.sqrt(max(0.,1-y*y))
        phi = 2*math.pi*((rotation+sample*.61803398875)%1)
        dirs.append((math.cos(phi)*r,y,math.sin(phi)*r))
    return p, dirs


def probe_values(tris, light_values, tree, origin, span):
    values = []
    for id in range(720):
        p, dirs = probe_rays(id,origin,span)
        value = 0.
        for d in dirs:
            best, limit = None, INF
            for k in tree.visit(p,d,lambda:limit,counters()):
                h = hit_tri(tris[k],p,d,limit,min_t=.20)
                if h:
                    best, limit = k, h[0]
            if best is not None:
                t = tris[best]
                normal = unit(cross(sub(t[1],t[0]),sub(t[2],t[0])))
                value += max(0.,dot(normal,mul(d,-1)))*(.24+light_values[best])*4/6
        values.append(value)
    return values


def probe_may_hit(box, p, d):
    scale = max(1.,*(abs(v-o) for corner in box for v,o in zip(corner,p)))
    return hit_box(box,p,d,INF,.002*(1+scale))


def check_lighting():
    floor = floor_mesh()
    before = floor+panel(3.)
    after = floor+panel(7.)
    swept = union([bounds(p for t in before[-2:] for p in t),
                   bounds(p for t in after[-2:] for p in t)])
    lights = [((3.,6.,5.),9.),((14.,5.,12.),6.)]
    btree = Tree([bounds(t) for t in before])
    atree = Tree([bounds(t) for t in after])
    old, new = direct(before,lights,btree), direct(after,lights,atree)
    changed = {i for i,(a,b) in enumerate(zip(old,new)) if abs(a-b)>1e-10}
    assert changed, 'lighting test has no changed values'
    origin, span = (-3.,.1,-3.), (22.,8.,22.)
    old_probe = probe_values(before,old,btree,origin,span)
    new_probe = probe_values(after,new,atree,origin,span)
    changed_probes = {i for i,(a,b) in enumerate(zip(old_probe,new_probe)) if abs(a-b)>1e-10}
    assert changed_probes, 'probe test has no changed values'
    results = []
    for size in (16,256):
        boxes = group_data(after,size)
        dirty = {i//size for i in range(len(floor),len(after))}
        for light in lights:
            if may_light(swept,light):
                dirty.update(i for i,box in enumerate(boxes) if may_light(box,light))
        missed = {i for i in changed if i//size not in dirty}
        assert not missed, ('missed lighting',size,missed)
        selected = set()
        for id in range(720):
            p, dirs = probe_rays(id,origin,span)
            if any(probe_may_hit(box,p,d) for d in dirs for box in [swept]+[boxes[g] for g in dirty]):
                selected.add(id)
        assert not changed_probes-selected, ('missed probes',size,changed_probes-selected)
        results.append(dict(group_size=size, total_groups=len(boxes), dirty_groups=len(dirty),
                            changed_triangles=len(changed), total_triangles=len(after),
                            selected_probes=len(selected), total_probes=720,
                            changed_probes=len(changed_probes),
                            sparse_lighting_policy='full fallback' if len(dirty)*4>=len(boxes)*3 else 'eligible',
                            sparse_probe_policy='full fallback' if (len(dirty)*4>=len(boxes)*3 or
                                len(dirty)+1>24 or len(selected)*4>=720*3) else 'eligible'))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    start = time.perf_counter()
    report = dict(scope='Synthetic CPU reference only; no WARP, GPU or HLSL execution',
                  seed=18035, ray_traversal=check_trace(), lighting=check_lighting(),
                  assertions='passed')
    report['python_elapsed_seconds'] = round(time.perf_counter()-start,3)
    output = json.dumps(report,indent=2,ensure_ascii=False)+'\n'
    if args.report:
        args.report.parent.mkdir(parents=True,exist_ok=True)
        args.report.write_text(output,encoding='utf-8')
    print(output,end='')


if __name__ == '__main__':
    main()
