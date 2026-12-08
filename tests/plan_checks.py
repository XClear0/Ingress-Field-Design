"""Independent execution, inventory, geometry and walking-route checks."""
import csv
import itertools
import json
import math
from pathlib import Path


def read_plan(path):
    return json.loads(Path(path).read_text(encoding="utf-8").split("Plan JSON:\n",1)[1])


def validate_plan(test, plan, directory=None):
    portals={p["ref"]:p for p in plan["portals"]}
    positions={k:tuple(map(float,p["latlng"].split(","))) for k,p in portals.items()}
    def distance(a,b):
        lat1,lng1=map(math.radians,positions[a]);lat2,lng2=map(math.radians,positions[b])
        v=math.sin((lat1-lat2)/2)**2+math.cos(lat1)*math.cos(lat2)*math.sin((lng1-lng2)/2)**2
        return 6371.0088*2*math.asin(min(1,math.sqrt(v)))
    selected=[k for k,p in portals.items() if p["selected"]]
    test.assertEqual(len(selected),plan["selectedPortalCount"])
    lat0,lng0=map(math.radians,positions[selected[0]])
    projected={}
    for k in selected:
        lat,lng=map(math.radians,positions[k]);delta=lng-lng0
        denominator=math.sin(lat0)*math.sin(lat)+math.cos(lat0)*math.cos(lat)*math.cos(delta)
        test.assertGreater(denominator,0)
        projected[k]=(math.cos(lat)*math.sin(delta)/denominator,
                      (math.cos(lat0)*math.sin(lat)-math.sin(lat0)*math.cos(lat)*math.cos(delta))/denominator)
    scale=max(math.hypot(*v) for v in projected.values())
    projected={k:(x/scale,y/scale) for k,(x,y) in projected.items()}
    def side(a,b,c):
        ax,ay=projected[a];bx,by=projected[b];cx,cy=projected[c]
        return (bx-ax)*(cy-ay)-(by-ay)*(cx-ax)
    def inside(triangle,p):
        a,b,c=triangle;values=(side(a,b,p),side(b,c,p),side(c,a,p))
        return min(values)>1e-10 or max(values)<-1e-10
    def edge(a,b):
        return tuple(sorted((a,b)))
    graph={edge(e["from"],e["to"]) for e in plan["existingLinks"]}
    fields={tuple(sorted(t)) for t in itertools.combinations(selected,3)
            if all(e in graph for e in itertools.combinations(sorted(t),2)) and abs(side(*t))>1e-10}
    initial=len(fields)
    test.assertEqual(initial,plan["existingFieldCount"])
    outgoing={k:0 for k in portals};required={}
    for e in plan["existingLinks"]: outgoing[e["from"]]+=1
    for index,step in enumerate(plan["steps"],1):
        a,b=step["from"],step["to"]
        test.assertEqual(step["step"],index)
        test.assertNotIn(edge(a,b),graph)
        test.assertTrue(distance(a,b)<2 or not any(inside(t,a) for t in fields),step)
        common=[c for c in selected if edge(a,c) in graph and edge(b,c) in graph]
        created=[]
        for sign in (-1,1):
            candidates=[c for c in common if sign*side(a,b,c)>1e-10]
            if candidates:
                third=max(candidates,key=lambda c:abs(side(a,b,c)))
                created.append(tuple(sorted((a,b,third))))
        test.assertEqual(len(created),step["fieldCount"])
        test.assertEqual(step["ap"],313+1250*len(created))
        fields.update(created);graph.add(edge(a,b));outgoing[a]+=1;required[b]=required.get(b,0)+1
    test.assertEqual(len(fields),plan["fieldCount"])
    test.assertEqual(len(fields)-initial,plan["newFieldCount"])
    test.assertEqual({tuple(sorted(t)) for t in plan["fields"]},fields)
    test.assertEqual(plan["ap"],313*len(plan["steps"])+1250*(len(fields)-initial))
    test.assertEqual(plan["keyRequirements"],required)
    for ref,p in portals.items():
        test.assertLessEqual(outgoing[ref],24 if p["sbul"] else 8)
        test.assertEqual(p["keysRequired"],required.get(ref,0))
        test.assertEqual(p["keysToFarm"],max(0,required.get(ref,0)-p["keysAvailable"]))
    for (a,b),(c,d) in itertools.combinations(graph,2):
        if len({a,b,c,d})==4:
            test.assertFalse(side(a,b,c)*side(a,b,d)<-1e-18 and side(c,d,a)*side(c,d,b)<-1e-18)
    route=plan["walkingRoute"]
    test.assertEqual(route["distanceModel"],"great_circle")
    visits=route["visits"]
    test.assertEqual(route["visitCount"],len(visits))
    if route["startInputId"] is not None:
        test.assertEqual(visits[0]["inputId"],route["startInputId"])
    inventory={k:p["keysAvailable"] for k,p in portals.items()}
    farms={};steps=[];total=0.;previous=None;linking=False
    for index,visit in enumerate(visits,1):
        ref=visit["portal"]
        test.assertIn(ref,portals);test.assertEqual(index,visit["visit"])
        test.assertEqual(visit["portalNumber"],portals[ref]["number"])
        travel=0 if previous is None else distance(previous,ref)
        total+=travel
        test.assertAlmostEqual(travel,visit["walkFromPreviousKm"],places=7)
        test.assertAlmostEqual(total,visit["cumulativeKm"],places=7)
        if visit["keysToFarm"]:
            test.assertFalse(linking,"Missing keys must be collected before linking.")
            farms[ref]=farms.get(ref,0)+visit["keysToFarm"];inventory[ref]+=visit["keysToFarm"]
        for number in visit["linkSteps"]:
            linking=True;step=plan["steps"][number-1]
            test.assertEqual(ref,step["from"]);test.assertEqual(index,step["visit"])
            test.assertGreater(inventory[step["to"]],0,"Link needs a key already in inventory.")
            inventory[step["to"]]-=1;steps.append(number)
        previous=ref
    test.assertEqual(steps,list(range(1,len(plan["steps"])+1)))
    test.assertEqual(farms,{k:p["keysToFarm"] for k,p in portals.items() if p["keysToFarm"]})
    test.assertAlmostEqual(total,route["distanceKm"],places=7)
    baseline=route["baselineVisitOrder"]
    baseline_distance=sum(distance(a,b) for a,b in zip(baseline,baseline[1:]))
    test.assertAlmostEqual(baseline_distance,route["baselineDistanceKm"],places=7)
    test.assertLessEqual(total,baseline_distance+1e-7)
    test.assertAlmostEqual(route["savedDistanceKm"],max(0,baseline_distance-total),places=7)
    if directory is not None:
        root=Path(directory)
        with (root/"agent_assignments.csv").open(encoding="utf-8",newline="") as stream:
            rows=list(csv.reader(stream))
        test.assertEqual(rows[0],["LinkNum","Agent","OriginNum","OriginName","DestinationNum","DestinationName"])
        test.assertEqual(rows[1:],[[str(s["step"]),"1",str(portals[s["from"]]["number"]),portals[s["from"]]["name"],str(portals[s["to"]]["number"]),portals[s["to"]]["name"]] for s in plan["steps"]])
        with (root/"walking-route.csv").open(encoding="utf-8",newline="") as stream:
            rows=list(csv.DictReader(stream))
        test.assertEqual(len(rows),len(visits))
        for row,visit in zip(rows,visits):
            test.assertEqual(int(row["Visit"]),visit["visit"])
            test.assertEqual(int(row["PortalNum"]),visit["portalNumber"])
            test.assertEqual(row["PortalName"],visit["name"])
        drawing=json.loads((root/"walking-route.drawtools.json").read_text(encoding="utf-8"))
        if len(visits)>1:
            test.assertEqual(drawing[0]["latLngs"],[{"lat":v["lat"],"lng":v["lng"]} for v in visits])
