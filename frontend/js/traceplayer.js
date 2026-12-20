// traceplayer.js - turns the REAL Dijkstra trace (returned by the C++ backend) into the picture
// state at any step. Pure logic, no DOM, unit-tested with `node --test`.
//
// The trace is a list of events: start, visit, examine, relax, reject, blocked, finish.
// stateAt(trace, n) replays the first n events and reports:
//   visited       Set of location ids whose cost is FINAL (taken out of the heap)
//   cost          Map id -> best cost found so far (km-equivalent, traffic-adjusted)
//   previous      Map id -> id we came from on the best route found so far
//   examinedRoads Set of road ids that were looked at
//   relaxedRoads  Set of road ids that gave a neighbour a cheaper cost
//   rejectedRoads Set of road ids that did not help
//   blockedRoads  Set of road ids skipped because they are blocked
//   current       the event that was just applied (or null at step 0)
//   finished      true once the last event was applied
// Nothing here calculates a route: it only REPLAYS what the backend recorded.

export function stateAt(trace, steps) {
  const events = trace && Array.isArray(trace.events) ? trace.events : [];
  const count = Math.max(0, Math.min(Number.isFinite(steps) ? Math.floor(steps) : 0, events.length));
  const state = {
    steps: count, total: events.length,
    visited: new Set(), cost: new Map(), previous: new Map(),
    examinedRoads: new Set(), relaxedRoads: new Set(), rejectedRoads: new Set(), blockedRoads: new Set(),
    visitOrder: [], current: null, finished: false
  };
  for (let i = 0; i < count; i++) {
    const e = events[i];
    state.current = e;
    switch (e.type) {
      case 'start': state.cost.set(e.vertex, 0); break;
      case 'visit': state.visited.add(e.vertex); state.visitOrder.push(e.vertex); break;
      case 'examine': state.examinedRoads.add(e.roadId); break;
      case 'relax':
        state.relaxedRoads.add(e.roadId);
        state.cost.set(e.neighbour, e.costAfter);
        state.previous.set(e.neighbour, e.vertex);
        break;
      case 'reject': state.rejectedRoads.add(e.roadId); break;
      case 'blocked': state.blockedRoads.add(e.roadId); break;
      case 'finish': state.finished = true; break;
      default: break;
    }
  }
  return state;
}

// One short sentence describing an event (shown under the picture).
export function describeEvent(event, nameOf = (id) => id) {
  if (!event) return 'Press Play or Step to watch Dijkstra explore the road network.';
  const fmt = (x) => (x === null || x === undefined ? '∞' : String(Number(Number(x).toFixed(2))));
  switch (event.type) {
    case 'start': return `Start at ${nameOf(event.vertex)} with cost 0.`;
    case 'visit': return `Visit ${nameOf(event.vertex)}: its cost ${fmt(event.costAfter)} is now final (smallest in the heap).`;
    case 'examine': return `Look at the road ${nameOf(event.vertex)} → ${nameOf(event.neighbour)}: cost via this road = ${fmt(event.costAfter)}.`;
    case 'relax': return `Relax: ${nameOf(event.neighbour)} improves from ${fmt(event.costBefore)} to ${fmt(event.costAfter)}.`;
    case 'reject': return `Reject: ${nameOf(event.neighbour)} is already reachable at ${fmt(event.costBefore)}, which is not worse than ${fmt(event.costAfter)}.`;
    case 'blocked': return `Blocked road ${nameOf(event.vertex)} → ${nameOf(event.neighbour)} is skipped.`;
    case 'finish': return event.costAfter === null || event.costAfter === undefined
      ? 'Finished: the destination can NOT be reached (no road, or every route is blocked).'
      : `Finished: the destination was reached with final cost ${fmt(event.costAfter)}.`;
    default: return '';
  }
}

// A small playback controller (timer-based). `onChange(stepCount)` is called after every change.
export function createPlayer(totalSteps, onChange, { intervalMs = 450, setTimer = setInterval, clearTimer = clearInterval, stride = 1 } = {}) {
  let steps = 0, total = totalSteps, timer = null, speed = intervalMs;
  const emit = () => onChange(steps);
  const stopTimer = () => { if (timer !== null) { clearTimer(timer); timer = null; } };
  const tick = () => { if (steps >= total) { stopTimer(); emit(); return; } steps = Math.min(total, steps + stride); if (steps >= total) stopTimer(); emit(); };
  return {
    get steps() { return steps; },
    get total() { return total; },
    get playing() { return timer !== null; },
    setTotal(n) { stopTimer(); total = n; steps = 0; emit(); },
    play() { if (total === 0) return; if (steps >= total) steps = 0; stopTimer(); timer = setTimer(tick, speed); emit(); },
    pause() { stopTimer(); emit(); },
    step() { stopTimer(); if (steps < total) steps += 1; emit(); },
    back() { stopTimer(); if (steps > 0) steps -= 1; emit(); },
    replay() { stopTimer(); steps = 0; emit(); if (total > 0) { timer = setTimer(tick, speed); } },
    toEnd() { stopTimer(); steps = total; emit(); },
    setSpeed(ms) { speed = ms; if (timer !== null) { stopTimer(); timer = setTimer(tick, speed); } },
    destroy() { stopTimer(); }
  };
}
