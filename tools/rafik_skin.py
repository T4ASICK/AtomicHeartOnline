"""Preview-only piston-tip skinning; keep original mounting eyes rigid."""
import copy
import math

def subtract(a, b):
    return [x-y for x,y in zip(a,b)]


def unit(v):
    size=math.sqrt(sum(x*x for x in v))
    if size<1e-8:
        raise ValueError('Degenerate actuator axis')
    return [x/size for x in v]


def prepare_actuator_skin(mesh):
    """Give short rod tips a translation driver, without scaling their radius.

    The cooked bind mesh has collapsed short rods on arms and ankles. Only
    their shaft vertices slide; the mounting eye and barrel keep their shape.
    These four extra controls exist only in the private offline preview.
    """
    skeleton = mesh['skeleton']
    bones = {b['name']: b for b in skeleton}
    if any('actuator_extension' in b for b in skeleton):
        raise ValueError('Actuator tip skinning already prepared')
    for side in ('L','R'):
        for family in ('Arm','Leg2'):
            rod = family+'HydraulicD_'+side
            barrel = family+'HydraulicU_'+side
            axis = unit(subtract(bones[barrel]['p'],bones[rod]['p']))
            def projection(point, origin, direction):
                return sum(a*b for a,b in zip(subtract(point,origin),direction))
            def points(name):
                return [p for p,j,w in zip(mesh['positions'],mesh['joints'],mesh['weights'])
                        if name in j and w[j.index(name)]>.5]
            tip = max(projection(p,bones[rod]['p'],axis) for p in points(rod))
            sleeve = max(projection(p,bones[barrel]['p'],[-v for v in axis]) for p in points(barrel))
            if not math.isfinite(tip+sleeve) or tip<=.5 or sleeve<=0:
                raise ValueError('Unsupported piston-tip geometry')
            name = 'Preview_'+rod+'_Tip'
            helper = copy.deepcopy(bones[rod])
            helper.update(name=name,parent=skeleton.index(bones[rod]),local_p=[0,0,0],
                          local_q=[0,0,0,1],local_s=[1,1,1],
                          actuator_extension=dict(rod=rod,barrel=barrel,tip=tip,sleeve=sleeve,overlap=1))
            skeleton.append(helper)
            start,end=tip*.6,tip-.2
            moved=0
            for p,j,w in zip(mesh['positions'],mesh['joints'],mesh['weights']):
                if rod not in j:
                    continue
                amount=max(0,min(1,(projection(p,bones[rod]['p'],axis)-start)/(end-start)))
                if amount<=1e-8:
                    continue
                slot=j.index(rod)
                weight=w[slot]*amount
                if amount>=1-1e-8:
                    j[slot]=name
                else:
                    w[slot]-=weight
                    j.append(name)
                    w.append(weight)
                moved+=1
            if not moved:
                raise ValueError('No rod shaft vertices selected')
    return mesh
