"""End-to-end test of the complete ambulance journey (Python Playwright, headless Chromium).

Run resq_server first, then:   python tests/e2e/journey_e2e.py http://127.0.0.1:18123 [screenshot_folder]
Drives the real UI against the real C++ server and checks the marker's real on-screen coordinates.
"""
import json, math, sys, time, urllib.request
from playwright.sync_api import sync_playwright

BASE = sys.argv[1] if len(sys.argv) > 1 else "http://127.0.0.1:8080"
SHOTS = sys.argv[2] if len(sys.argv) > 2 else None
fails, checks = [], 0

def check(cond, text):
    global checks
    checks += 1
    print(("  ok   " if cond else "  FAIL ") + text)
    if not cond:
        fails.append(text)

def api(method, path, body=None):
    req = urllib.request.Request(BASE + path, method=method, data=None if body is None else json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json"})
    try:
        return json.load(urllib.request.urlopen(req))
    except urllib.error.HTTPError as e:
        return json.load(e)

def trip_of(eid):
    for t in api("GET", "/api/simulation")["trips"]:
        if t["emergencyId"] == eid:
            return t["trip"]
    return None

with sync_playwright() as p:
    browser = p.chromium.launch()
    page = browser.new_page(viewport={"width": 1500, "height": 900})
    problems = []
    page.on("pageerror", lambda e: problems.append(str(e)))
    page.on("console", lambda m: problems.append(m.text) if m.type == "error" else None)

    def marker():
        """Marker state read from the real DOM of the Dijkstra web."""
        return page.evaluate("""() => {
            const m = document.querySelector('svg.web-svg [data-testid=ambulance-marker]');
            if (!m || m.getAttribute('display') === 'none') return null;
            return { x: parseFloat(m.dataset.x), y: parseFloat(m.dataset.y), at: m.dataset.at, from: m.dataset.from,
                     to: m.dataset.to, leg: m.dataset.leg, fraction: parseFloat(m.dataset.fraction), arrived: m.dataset.arrived === '1' };
        }""")
    def status():
        return page.inner_text("[data-testid=journey-status]")
    def nodes():
        return page.evaluate("""() => Object.fromEntries([...document.querySelectorAll('svg.web-svg circle[data-location-id]')]
            .map(c => [c.dataset.locationId, [parseFloat(c.getAttribute('cx')), parseFloat(c.getAttribute('cy'))]]))""")
    def dist(a, b):
        return math.hypot(a[0] - b[0], a[1] - b[1])

    api("POST", "/api/admin/reset", {"confirm": True})
    api("PUT", "/api/settings", {"timeScale": 30})          # 1 real second = 0.5 simulated minutes
    api("POST", "/api/emergencies", {"locationId": "N16", "description": "Journey e2e", "priority": "High"})

    print("Dispatch (steps 1-2)")
    page.goto(BASE + "/#/dispatch?e=EM-0001")
    page.wait_for_selector("[data-testid=recommended-id]")
    page.click("[data-testid=confirm-assignment]")
    page.click("dialog button:has-text('Assign ambulance')")
    page.wait_for_selector("[data-testid=assigned-ambulance]")
    page.wait_for_selector("[data-testid=hospital-H02]")
    page.check("[data-testid=hospital-H02]")
    page.click("[data-testid=save-hospital]")
    page.wait_for_selector("[data-testid=start-trip]:not([disabled])")
    print("Choosing the hospital shows the second Dijkstra search in different colours")
    page.wait_for_function("(document.querySelector('[data-testid=web-stage]') || {}).textContent?.includes('Stage 2')", timeout=10000)
    check(True, "right after the hospital is chosen the diagram shows 'Stage 2: emergency to hospital'")
    page.wait_for_function("document.querySelectorAll(\"svg.web-svg line[stroke='#B388FF']\").length >= 1", timeout=15000)
    check(True, "stage 2 exploration is drawn in violet (stage 1 uses green)")
    page.wait_for_function("document.querySelectorAll(\"svg.web-svg line[stroke='#FF4FD8']\").length >= 1", timeout=15000)
    check(True, "the stage 2 route is drawn in pink (stage 1 route is blue)")
    check("Other stage" in page.inner_text("[data-testid=web-legend]"), "the legend explains both stages")
    em = api("GET", "/api/emergencies/EM-0001")
    route1 = [l["id"] for l in em["ambulanceRoute"]["locations"]]
    route2 = [l["id"] for l in em["hospitalRoute"]["locations"]]
    base_id, pickup_id, hospital_id = route1[0], route1[-1], route2[-1]
    check(route2[0] == pickup_id, f"stage 2 starts where stage 1 ended ({pickup_id})")
    page.wait_for_function("document.querySelector('svg.web-svg [data-testid=ambulance-marker]')?.getAttribute('display') === 'block'")
    m = marker()
    check(m and m["at"] == base_id, f"before the trip starts the ambulance stands at its base {base_id}")
    check("trip not started" in status(), f"status: {status()}")
    page.wait_for_function(f"document.querySelectorAll(\"svg.web-svg line[stroke='#36B9FF']\").length >= {len(route1) - 1}", timeout=8000)
    check(True, "route to the emergency is drawn in electric blue before the trip starts")

    print("Stage 1: ambulance to emergency (steps 3-4)")
    page.click("[data-testid=start-trip]")
    page.click("dialog button:has-text('Start trip')")
    page.wait_for_function("document.querySelector('[data-testid=journey-status]').textContent.includes('En route to emergency')", timeout=10000)
    check(True, "status: En route to emergency")

    pos = nodes()
    samples, phase_seen = [], set()
    chips_seen, green_seen = set(), 0
    t_end = time.time() + 40
    while time.time() < t_end:
        m = marker()
        if m: samples.append((m["x"], m["y"], m["leg"], m["at"], m["from"], m["to"]))
        s = status()
        phase_seen.add(s)
        info = page.evaluate("() => [(document.querySelector('[data-testid=web-stage]') || {}).textContent || '', document.querySelectorAll(\"svg.web-svg line[stroke='#39FF88']\").length]")
        chips_seen.add(info[0]); green_seen = max(green_seen, info[1])
        if "Emergency reached" in s:
            break
        time.sleep(0.12)
    check(any("Stage 1" in c for c in chips_seen), "when the trip starts the diagram goes back to 'Stage 1: ambulance to emergency'")
    check(green_seen >= 1, "stage 1 exploration is drawn in green")
    leg1 = [s for s in samples if s[2] == "ambulance"]
    check(len({(round(s[0]), round(s[1])) for s in leg1}) >= 10, f"marker took many distinct positions on stage 1 ({len({(round(s[0]), round(s[1])) for s in leg1})})")
    steps = [dist(leg1[i][:2], leg1[i + 1][:2]) for i in range(len(leg1) - 1)]
    check(max(steps) < 45, f"marker never teleports (largest jump between samples {max(steps):.1f}px)")
    for node in route1:
        nearest = min(dist(s[:2], pos[node]) for s in leg1)
        check(nearest < 12, f"marker drove through route node {node} (closest {nearest:.1f}px)")
    off_route = [s for s in leg1 if not ((s[4] in route1) and (s[5] in route1) or s[3] in route1)]
    check(not off_route, "marker only ever sits on the planned route's roads")
    check("Emergency reached — patient picked up" in status(), f"status: {status()}")
    m = marker()
    check(m["at"] == pickup_id, f"marker is exactly at the emergency {pickup_id} when the patient is picked up")
    check(m["arrived"], "the marker shows the 'arrived' state (green ring) at the emergency")
    if SHOTS: page.screenshot(path=f"{SHOTS}/journey_pickup.png")

    print("Stage 2: emergency to hospital (steps 5-7)")
    page.wait_for_function("document.querySelector('[data-testid=journey-status]').textContent.includes('En route to hospital')", timeout=15000)
    check(True, "status: En route to hospital")
    check(page.get_attribute("[data-testid=leg-hospital]", "aria-pressed") == "true", "the diagram switched to the emergency-to-hospital Dijkstra route")
    check("Stage 2" in page.inner_text("[data-testid=web-stage]"), "stage label says Stage 2 while driving to the hospital")
    page.wait_for_function("document.querySelectorAll(\"svg.web-svg line[stroke='#B388FF']\").length >= 1", timeout=15000)
    check(page.locator("svg.web-svg line[stroke='#FF4FD8']").count() >= 1, "pink stage 2 route is on screen while the ambulance drives it")
    check(page.locator("svg.web-svg line[stroke-dasharray='9 6']").count() >= 1, "stage 1 route stays visible (faint dashed) next to the stage 2 route")
    check(page.locator("svg.web-svg [data-testid=ambulance-marker]").count() == 1, "one single ambulance marker continues (no second marker)")
    time.sleep(0.8)
    m = marker()
    check(m["leg"] == "hospital" and m["from"] in route2, f"the same marker now drives the hospital route (from {m['from']})")
    if SHOTS: page.screenshot(path=f"{SHOTS}/journey_stage2.png")
    samples2 = []
    t_end = time.time() + 45
    while time.time() < t_end and "journey completed" not in status():
        m = marker()
        if m: samples2.append((m["x"], m["y"], m["leg"]))
        time.sleep(0.12)
    page.wait_for_timeout(600)
    final = marker()
    if final: samples2.append((final["x"], final["y"], "hospital"))
    leg2 = [s for s in samples2 if s[2] == "hospital"]
    for node in route2[1:]:
        nearest = min(dist(s[:2], pos[node]) for s in leg2) if leg2 else 999
        check(nearest < 12, f"marker drove through hospital-route node {node} (closest {nearest:.1f}px)")
    check("Patient delivered — journey completed" in status(), f"status: {status()}")
    page.wait_for_timeout(700)
    m = marker()
    check(m and m["at"] == hospital_id, f"marker ends exactly at the hospital {hospital_id}")
    check(m["arrived"], "the marker shows the 'arrived' state (green ring) at the hospital")
    check(api("GET", "/api/emergencies/EM-0001")["status"] == "Completed", "trip record is Completed")
    check(all(a["status"] == "Available" for a in api("GET", "/api/ambulances")["ambulances"]), "ambulance is Available again")
    check(page.inner_text("[data-testid=journey-progress]") == "" and page.get_attribute("[data-testid=journey-progress]", "aria-valuenow") == "100", "journey progress is 100%")
    if SHOTS: page.screenshot(path=f"{SHOTS}/journey_done.png")

    print("Speed, pause, resume (steps 8-9) on a second trip")
    api("POST", "/api/emergencies", {"locationId": "N18", "description": "Second journey", "priority": "High"})
    rec = api("POST", "/api/dispatch/recommend", {"emergencyId": "EM-0002"})
    amb = rec["recommended"]["ambulanceId"]
    api("POST", "/api/dispatch/confirm", {"emergencyId": "EM-0002", "ambulanceId": amb})
    api("PUT", "/api/emergencies/EM-0002/hospital", {"hospitalId": "H01"})
    api("PUT", "/api/settings", {"timeScale": 5})
    started = api("PATCH", "/api/emergencies/EM-0002/status", {"status": "EnRoute"})
    page.goto(BASE + "/#/dispatch?e=EM-0002")
    page.wait_for_selector("[data-testid=journey-status]")
    page.wait_for_function("document.querySelector('[data-testid=journey-status]').textContent.includes('En route')")

    def rate(seconds=2.0):
        # speed of the simulation clock in simulated minutes per real second (simMinutes has 0.001 resolution)
        a = api("GET", "/api/simulation")["simMinutes"]; t0 = time.time(); time.sleep(seconds)
        b = api("GET", "/api/simulation")["simMinutes"]; t1 = time.time()
        return (b - a) / (t1 - t0)
    slow = rate()
    b0, t0 = trip_of("EM-0002")["elapsedMinutes"], time.time()
    page.select_option("[data-testid=sim-speed]", "30")
    page.wait_for_timeout(200)
    b1, t1 = trip_of("EM-0002")["elapsedMinutes"], time.time()
    allowed = (t1 - t0) * 30 / 60 + 0.05            # even at the NEW speed this is the most that real time allows
    check(0 <= b1 - b0 <= allowed, f"changing the speed does not make the ambulance jump ({b1 - b0:.3f} min, at most {allowed:.3f} possible)")
    fast = rate()
    check(5.0 < fast / slow < 7.5, f"6x speed (5x -> 30x) moves the ambulance ~6x faster (ratio {fast / slow:.2f})")
    page.click("[data-testid=mode-diagram]")
    page.wait_for_selector("[data-testid=schematic-map] [data-testid=ambulance-marker]")
    check(page.evaluate("document.querySelector('[data-testid=schematic-map] [data-testid=ambulance-marker]').getAttribute('display')") == "block", "the ambulance marker also shows on the schematic Diagram view")
    page.click("[data-testid=mode-web]")
    page.wait_for_selector("svg.web-svg")
    page.wait_for_function("document.querySelector('svg.web-svg [data-testid=ambulance-marker]')?.getAttribute('display') === 'block'")

    page.click("[data-testid=sim-toggle]")
    page.wait_for_function("document.querySelector('[data-testid=sim-state]').textContent.includes('paused')")
    check("Resume" in page.inner_text("[data-testid=sim-toggle]"), "button now says Resume simulation")
    page.wait_for_timeout(500)
    m1 = marker(); t1 = trip_of("EM-0002")
    time.sleep(1.5)
    m2 = marker(); t2 = trip_of("EM-0002")
    check(m1 and m2 and dist((m1["x"], m1["y"]), (m2["x"], m2["y"])) < 0.5, "paused: the marker does not move")
    check(t1["elapsedMinutes"] == t2["elapsedMinutes"] and t2["paused"], "paused: the server clock stands still")
    page.click("[data-testid=sim-toggle]")
    page.wait_for_function("document.querySelector('[data-testid=sim-state]').textContent.includes('running')")
    page.wait_for_timeout(400)
    m3 = marker()
    check(dist((m2["x"], m2["y"]), (m3["x"], m3["y"])) < 40, f"resume continues from the same place ({dist((m2['x'], m2['y']), (m3['x'], m3['y'])):.1f}px away)")
    page.wait_for_timeout(1200)
    m4 = marker()
    check(dist((m3["x"], m3["y"]), (m4["x"], m4["y"])) > 1 or "journey completed" in status(), "after resume the ambulance moves again")

    print("Reset (step 10)")
    page.click("[data-testid=sim-toggle]")                 # pause first: reset must also un-pause
    page.wait_for_function("document.querySelector('[data-testid=sim-state]').textContent.includes('paused')")
    page.click("[data-testid=reset-demo]")
    page.click("dialog button:has-text('Reset demo')")
    page.wait_for_function("document.querySelector('[data-testid=sim-state]').textContent.includes('running')", timeout=8000)
    check(True, "reset: the simulation clock runs again")
    check(marker() is None, "reset: the ambulance marker is gone")
    check(api("GET", "/api/simulation")["trips"] == [], "reset: no trips remain")
    check(all(a["status"] == "Available" for a in api("GET", "/api/ambulances")["ambulances"]), "reset: every ambulance is Available at its base")
    check("No ambulance dispatched" in status(), f"reset: status text is back to '{status()}'")
    check(len(problems) == 0, f"no browser console or page errors {problems[:3]}")
    browser.close()

api("PUT", "/api/settings", {"timeScale": 10})
api("POST", "/api/admin/reset", {"confirm": True})
print(f"\n{checks} checks, {len(fails)} failed")
sys.exit(1 if fails else 0)
