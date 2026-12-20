# Feature baseline (17 December 2026)
Recheck this list after every change. Checked with an automated browser run on Linux.

## Checked and working
- Register an emergency (Cardiac, High) and open it in Live Dispatch
- Assign the recommended ambulance (with confirmation)
- Save a hospital (Sheikh Khalifa Bin Zayed, cardiac) and start the trip (with confirmation)
- Complete the trip with "Complete now"
- Traffic buttons: Clear, Moderate, Rush hour, Heavy, Reset traffic
- Map: zoom in, zoom out, fit
- 38 frontend unit tests

"Working" means the button could be used without a page error; results were not checked value by value.

## Present but not yet checked
- Dijkstra play, step, back, replay, speed; pause simulation
- Clicking a road to change its traffic; recalculate dispatch; reset demo
- Records search, filters and details; fleet filters; hospital distances; settings
- A trip finishing by itself; phone layout; Windows build; C++ tests
