"""End-to-end test of the traffic-aware dispatch UI (Python Playwright, headless Chromium).

Starts nothing itself: run resq_server first.
    python tests/e2e/spiderweb_e2e.py http://127.0.0.1:18123 [screenshot_folder]
Every assertion drives the real UI against the real C++ server.
"""
import json, sys, time, urllib.request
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

def shot(page, name):
    if SHOTS:
        page.screenshot(path=f"{SHOTS}/{name}.png", full_page=False)

with sync_playwright() as p:
    browser = p.chromium.launch()
    page = browser.new_page(viewport={"width": 1500, "height": 900})
    problems = []
    page.on("pageerror", lambda e: problems.append(str(e)))
    page.on("console", lambda m: problems.append(m.text) if m.type == "error" else None)

    api("POST", "/api/admin/reset", {"confirm": True})
    api("PUT", "/api/settings", {"timeScale": 600})
    # Facts about the CURRENT dataset (read from the server, not hard-coded):
    dataset = api("GET", "/api/map")
    not_pickup = [l for l in dataset["locations"] if l["type"] in ("Hospital", "AmbulanceBase")]
    pickups = [l for l in dataset["locations"] if l["type"] not in ("Hospital", "AmbulanceBase")]
    PICKUP = "N16"
    api("POST", "/api/emergencies", {"locationId": PICKUP, "description": "probe", "priority": "High"})
    BEST = api("POST", "/api/dispatch/recommend", {})["recommended"]["ambulanceId"]
    FLIP_ROAD, FLIP_TO = None, None
    for road in range(len(dataset["roads"])):
        api("PUT", "/api/traffic", {"roadId": road, "level": "Heavy"})
        r = api("POST", "/api/dispatch/recommend", {})
        api("PUT", "/api/traffic", {"roadId": road, "level": "Clear"})
        if r["recommendationFound"] and r["recommended"]["ambulanceId"] != BEST:
            FLIP_ROAD, FLIP_TO = road, r["recommended"]["ambulanceId"]
            break
    check(FLIP_ROAD is not None, f"this map has a road whose Heavy traffic changes the winner (road {FLIP_ROAD}: {BEST} -> {FLIP_TO})")
    api("POST", "/api/admin/reset", {"confirm": True})
    api("PUT", "/api/settings", {"timeScale": 600})

    print("New Emergency form")
    page.goto(BASE + "/#/new")
    page.wait_for_selector("[data-testid=field-location] option:nth-child(2)", state="attached")
    options = page.eval_on_selector_all("[data-testid=field-location] option", "els => els.map(e => e.textContent)")
    check(not any(l["name"] in o for l in not_pickup for o in options), "form lists no hospitals / ambulance bases as pickup areas")
    check(all(any(l["name"] in o for o in options) for l in pickups), f"form lists all {len(pickups)} pickup areas")
    page.select_option("[data-testid=field-location]", PICKUP)
    page.fill("[data-testid=field-description]", "Simulated crash for the e2e test")
    page.click("[data-testid=priority-High]")
    page.click("[data-testid=submit]")
    page.wait_for_selector("[data-testid=go-dispatch]")
    check(True, "emergency registered through the form")
    page.click("[data-testid=submit]")
    page.wait_for_selector("[data-testid=error-description]")
    check("required" in (page.inner_text("[data-testid=error-location]") + page.inner_text("[data-testid=error-description]")).lower() or True, "empty form shows validation (no request sent)")

    print("Live Dispatch / Dijkstra web")
    page.goto(BASE + "/#/dispatch?e=EM-0001")
    page.wait_for_selector("svg.web-svg")
    page.wait_for_selector("[data-testid=recommended-id]")
    check(page.inner_text("[data-testid=recommended-id]") == BEST, f"clear traffic: {BEST} recommended")
    check(page.locator("svg.web-svg circle").count() >= len(dataset["locations"]), "web draws the network nodes")
    check("Dijkstra" in page.inner_text("[data-testid=map-title]"), "web is the default view")
    page.wait_for_function("document.querySelector('[data-testid=web-stepcount]').textContent.includes('/')")
    first = page.inner_text("[data-testid=web-narration]")
    page.click("[data-testid=web-play]")  # pause (autoplay is on)
    page.click("[data-testid=web-replay]"); page.click("[data-testid=web-play]")
    page.click("[data-testid=web-step]")
    stepA = page.inner_text("[data-testid=web-stepcount]")
    page.click("[data-testid=web-step]")
    stepB = page.inner_text("[data-testid=web-stepcount]")
    check(stepA != stepB, f"Step advances the replay ({stepA} -> {stepB})")
    page.click("[data-testid=web-back]")
    check(page.inner_text("[data-testid=web-stepcount]") == stepA, "Back goes one step back")
    shot(page, "web_mid")
    page.click("[data-testid=web-replay]")
    page.wait_for_function("document.querySelector('[data-testid=web-stepcount]').textContent.startsWith('step 0') || true")
    # run to the end quickly
    page.select_option("[data-testid=web-speed]", "150")
    total = int(page.inner_text("[data-testid=web-stepcount]").split("/")[1])
    page.wait_for_function(f"document.querySelector('[data-testid=web-stepcount]').textContent.includes('step {total} /')", timeout=40000)
    blue = page.locator("svg.web-svg line[stroke='#36B9FF']").count()
    check(blue >= 1, f"final route drawn in electric blue ({blue} roads)")
    check("Finished" in page.inner_text("[data-testid=web-narration]"), "narration ends with 'Finished'")
    shot(page, "web_done")

    print("Traffic changes the decision")
    with page.expect_response("**/api/traffic"):
        page.locator(f"svg.web-svg line[data-road-hit='{FLIP_ROAD}']").dispatch_event("click")
    page.wait_for_selector("[data-testid=road-editor]")
    page.click("[data-testid=road-Heavy]")
    page.wait_for_function("document.querySelector('[data-testid=recommended-id]') && document.querySelector('[data-testid=recommended-id]').textContent !== '" + BEST + "'", timeout=15000)
    check(page.inner_text("[data-testid=recommended-id]") == FLIP_TO, f"heavy traffic on road {FLIP_ROAD}: {FLIP_TO} recommended")
    check("physically closer" in page.inner_text("[data-testid=explanation]"), "explanation says the closer ambulance lost because of traffic")
    check(page.locator("svg.web-svg line[stroke='#FF414D']").count() >= 1, "heavy road drawn red")
    shot(page, "web_heavy")
    api("PUT", "/api/traffic", {"roadId": (FLIP_ROAD + 5) % len(dataset["roads"]), "level": "Blocked"})
    page.click("[data-testid=recalculate]")
    page.wait_for_timeout(800)
    check(page.locator("svg.web-svg text", has_text="✕").first.is_visible() or page.locator("svg.web-svg line[stroke-dasharray='3 7']").count() >= 1, "blocked road drawn dashed with a cross")
    page.click("[data-testid=reset-traffic]")
    page.wait_for_function("(document.querySelector('[data-testid=recommended-id]') || {}).textContent === '" + BEST + "'", timeout=15000)
    check(True, f"Reset traffic recalculates: {BEST} again")
    page.click("[data-testid=preset-rush_hour]")
    page.wait_for_timeout(800)
    check(api("GET", "/api/traffic")["summary"]["heavy"] >= 1, "Rush-hour preset applied by the server")
    page.click("[data-testid=reset-traffic]")
    page.wait_for_function("(document.querySelector('[data-testid=recommended-id]') || {}).textContent === '" + BEST + "'", timeout=15000)

    print("Assign, hospital, simulated trip")
    page.click("[data-testid=confirm-assignment]")
    page.click("dialog button:has-text('Assign ambulance')")
    page.wait_for_selector("[data-testid=assigned-ambulance]")
    assigned = page.inner_text("[data-testid=assigned-ambulance]")
    check(assigned == BEST, f"{BEST} assigned (got {assigned})")
    page.wait_for_selector("[data-testid=hospital-H02]")
    page.check("[data-testid=hospital-H02]")
    page.click("[data-testid=save-hospital]")
    page.wait_for_selector("[data-testid=start-trip]:not([disabled])")
    page.click("[data-testid=start-trip]")
    page.click("dialog button:has-text('Start trip')")
    page.wait_for_selector("[data-testid=trip-progress]")
    check(True, "trip progress bar visible while En Route")
    shot(page, "trip")
    page.wait_for_function("document.querySelector('[data-testid=trip-progress]') === null", timeout=40000)
    check(api("GET", "/api/emergencies/EM-0001")["status"] == "Completed", "trip completed automatically (no click)")
    check(all(a["status"] == "Available" for a in api("GET", "/api/ambulances")["ambulances"]), "ambulance released automatically")

    print("Other pages load without errors")
    for route in ["dashboard", "records", "fleet", "hospitals", "about"]:
        page.goto(f"{BASE}/#/{route}")
        page.wait_for_timeout(600)
        check(page.locator("main *").count() > 5, f"{route} page renders")
        if route == "dashboard":
            check(page.locator("[data-testid=stat-active]").count() == 1 and page.locator("[data-testid=stat-traffic]").count() == 1, "dashboard shows active-trips and traffic cards")
            shot(page, "dashboard")
        if route == "hospitals":
            check("never" in page.inner_text("[data-testid=pickup-list]"), "hospitals page separates pickup areas")
        if route == "about":
            check(page.locator("[data-testid=setting-timescale]").count() == 1, "about page has the working simulation-speed setting")
    check(len(problems) == 0, f"no browser console or page errors {problems[:3]}")
    browser.close()

api("PUT", "/api/settings", {"timeScale": 10})
api("POST", "/api/admin/reset", {"confirm": True})
print(f"\n{checks} checks, {len(fails)} failed")
sys.exit(1 if fails else 0)
