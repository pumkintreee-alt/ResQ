# ResQ System Architecture

## 1. Overview

ResQ is a C++17 emergency response and ambulance dispatch simulation developed as a Data Structures and Algorithms semester project.

The application follows a layered architecture. The browser handles user interaction and visualization, the REST API handles HTTP communication, and the C++ backend owns dispatch decisions, graph algorithms and application state.

## 2. Architecture Diagram

```mermaid
flowchart TD
    A["Browser Frontend<br/>HTML, CSS, JavaScript"] --> B["REST API<br/>cpp-httplib"]
    B --> C["Application / DispatchManager"]
    C --> D["Emergency Priority Queue<br/>Custom Min-Heap"]
    C --> E["Weighted Road Graph<br/>Adjacency List"]
    E --> F["Dijkstra Algorithm<br/>Traffic-Adjusted Costs"]
    F --> G["Ambulance Recommendation"]
    G --> H["Hospital Selection"]
    H --> I["Simulated Trip Lifecycle"]
    F --> J["Dijkstra Trace"]
    J --> A
    C --> K["JSON Persistence"]
```

## 3. Main Layers

| Layer | Main responsibility |
|---|---|
| Frontend | Displays dashboard, emergencies, fleet, hospitals and dispatch visualization. |
| REST API | Receives HTTP requests, validates input and returns JSON responses. |
| Application and services | Coordinates dispatch operations and enforces application rules. |
| DSA core | Implements heaps, graph traversal, Dijkstra and route reconstruction. |
| Persistence | Loads project datasets and saves/restores runtime state. |

## 4. Dispatch Workflow

1. The dispatcher registers an emergency.
2. The custom emergency priority queue orders pending emergencies.
3. The backend evaluates available ambulances.
4. Dijkstra calculates traffic-adjusted routes from ambulance bases to the emergency.
5. The system recommends the ambulance with the lowest traffic-adjusted ETA.
6. The dispatcher confirms the recommendation.
7. A hospital is selected for the emergency.
8. The backend manages the simulated ambulance journey.
9. The trip completes and the ambulance becomes available again.

## 5. Backend Authority

The C++ backend is the source of truth for dispatch decisions, route calculations, emergency status and trip lifecycle.

The frontend displays backend results and provides visualization controls. It does not independently decide which ambulance should be assigned.

## 6. Data and Simulation Boundaries

- The road-network visualization uses OpenStreetMap-derived data.
- Traffic conditions and ambulance movement are simulated.
- Travel-time estimates use an assumed average speed.
- There is no live ambulance GPS or real emergency-service integration.
- ResQ is an educational simulation, not a real emergency service.

## 7. Related Documentation

- [API Reference](API.md)
- [Frontend Architecture](FRONTEND.md)
- [Project Structure](PROJECT_STRUCTURE.md)
- [DSA Algorithms](../algorithms/README.md)
- [Viva Preparation](../VIVA_PREP.md)