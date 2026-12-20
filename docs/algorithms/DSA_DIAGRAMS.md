# ResQ — Data Structures and Algorithms Diagrams

This document provides visual explanations of the main data structures and algorithms implemented in ResQ.

## 1. Emergency Priority Queue — Custom Min-Heap

The emergency queue is a binary min-heap. Higher-priority emergencies are served first. If priorities are equal, the earlier emergency is served first (FIFO).

```mermaid
flowchart TD
    A["Highest-priority emergency"] --> B["Emergency 2"]
    A --> C["Emergency 3"]
    B --> D["Emergency 4"]
    B --> E["Emergency 5"]
    C --> F["Emergency 6"]
    C --> G["Emergency 7"]
```

**Main operations:**

- Insert: add at the end, then heapify up.
- Extract: replace the root with the last element, then heapify down.
- Peek: read the root without removing it.

**Complexity:** Insert O(log n), Extract O(log n), Peek O(1).

## 2. Graph — Adjacency List

ResQ represents the road network as an undirected weighted graph. Each location is a vertex, and each road is an edge with a distance and road name.

```mermaid
graph TD
    A["Location A"] ---|"Road 1 · 2 km"| B["Location B"]
    A ---|"Road 2 · 4 km"| C["Location C"]
    B ---|"Road 3 · 3 km"| D["Location D"]
    C ---|"Road 4 · 1 km"| D
```

Each vertex stores a list of its connected roads.

**Complexity:** Graph storage O(V + E).

## 3. BFS — Breadth-First Search

BFS uses a FIFO queue to visit reachable locations. ResQ uses it to check road-network connectivity.

```mermaid
flowchart TD
    A["Start at source"] --> B["Mark source visited"]
    B --> C["Add source to queue"]
    C --> D{"Queue empty?"}
    D -->|"No"| E["Remove front vertex"]
    E --> F["Visit unvisited neighbours"]
    F --> G["Mark neighbours and enqueue"]
    G --> D
    D -->|"Yes"| H["Traversal complete"]
```

**Complexity:** O(V + E).

## 4. Dijkstra — Traffic-Aware Shortest-Path Algorithm

Dijkstra finds the route with the lowest traffic-adjusted cost. ResQ uses its custom `VertexMinHeap` to process the lowest-cost unfinished vertex.

```mermaid
flowchart TD
    A["Select source and target"] --> B["Initialize costs and previous vertices"]
    B --> C["Push source into min-heap"]
    C --> D{"Heap empty or target visited?"}
    D -->|"No"| E["Pop lowest-cost entry"]
    E --> F{"Entry stale?"}
    F -->|"Yes"| D
    F -->|"No"| G["Visit vertex"]
    G --> H["Relax each available neighbour"]
    H --> I["Update cost and previous if better"]
    I --> J["Push updated entry"]
    J --> D
    D -->|"Yes"| K["Reconstruct route using previous"]
    K --> L["Return route and cost"]
```

**Complexity:** O((V + E) log V), as documented for the implementation.

## 5. Traffic-Adjusted Route Cost

Traffic changes the effective cost of a road:

| Traffic level | Multiplier |
|---|---:|
| Clear | ×1.0 |
| Moderate | ×1.5 |
| Heavy | ×2.5 |
| Blocked | Road skipped |

```text
Adjusted cost = Distance × Traffic multiplier

ETA (minutes) = Adjusted cost / Average speed × 60
```

Because the average speed is constant, minimising adjusted cost also minimises estimated travel time.

## 6. Ambulance Dispatch Workflow

```mermaid
flowchart TD
    A["Register emergency"] --> B["Emergency priority queue"]
    B --> C["Evaluate available ambulances"]
    C --> D["Run Dijkstra for each candidate"]
    D --> E["Compare traffic-adjusted ETAs"]
    E --> F["Recommend best ambulance"]
    F --> G["Dispatcher confirms"]
    G --> H["Select hospital"]
    H --> I["Simulate ambulance journey"]
    I --> J["Complete trip and update fleet"]
```

The backend makes dispatch and routing decisions. The frontend visualizes the results.

---

**Note:** ResQ is an educational simulation. Traffic conditions, ambulance movement and journey times are simulated, not live emergency-service data.