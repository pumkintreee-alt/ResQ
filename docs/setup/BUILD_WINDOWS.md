# Building and running ResQ on Windows (VS Code + MinGW-w64)

## 1. Install the tools (one time)

1. **VS Code** (https://code.visualstudio.com) and these extensions: *C/C++* (Microsoft) and *CMake Tools*.
2. **MSYS2** (https://www.msys2.org). Open the **"MSYS2 UCRT64"** terminal and run:
   ```
   pacman -Syu
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
   ```
   (`pacman -Syu` may ask you to close and reopen the terminal; run it again afterwards.)
3. Add `C:\msys64\ucrt64\bin` to the Windows **PATH**, then open a NEW PowerShell and check:
   ```
   g++ --version      # must be GCC 9 or newer (needed for <filesystem>)
   cmake --version    # must be 3.16 or newer
   ```
   `g++ -v` should show `Thread model: posix`.

## 2. Add the two libraries

Download `httplib.h` and `json.hpp` and put them where `third_party/README.txt` says:

```
third_party/httplib.h
third_party/nlohmann/json.hpp
```

## 3. Build with CMake in VS Code

1. *File > Open Folder...* and choose the `ResQ` folder.
2. `Ctrl+Shift+P` > **CMake: Select a Kit** > choose the *GCC ... mingw32 / UCRT64* kit.
3. `Ctrl+Shift+P` > **CMake: Configure**, then **CMake: Build**.
   If the two libraries are missing, configure prints a WARNING and builds only the DSA core and its tests.

Or in PowerShell from the `ResQ` folder:
```
cmake -S . -B build -G Ninja
cmake --build build
```

> After the folder reorganisation (Phase 2) the C++ sources live in `backend/`. If you built before, delete the old
> `build` folder first (`Remove-Item -Recurse -Force build`), because it remembers the old paths. All programs are still
> created directly inside `build\` (for example `.\build\resq_server.exe`).

## 4. Run the tests

```
.\build\resq_tests.exe        # DSA core unit tests (no libraries needed)
.\build\resq_api_tests.exe    # HTTP integration tests (needs the two libraries)
.\build\resq_api_traffic_tests.exe   # traffic / trace / trip API tests
node --test tests/frontend/unit.test.mjs   # frontend unit tests (needs Node.js, nothing to install)
.\build\resq_report.exe       # readable input / expected / actual table
```

## 5. Run the server

Run it from the **ResQ project folder** so the relative folders `data`, `state` and `frontend` are found:

```
.\build\resq_server.exe
```

Then open http://127.0.0.1:8080/ . Options: `--port 9000`, `--data <folder>`, `--state <file>`,
`--frontend <folder>`, `--host`, `--help`. The server listens on this computer only (127.0.0.1).
Press Ctrl+C to stop; every change is saved to `state/state.json` immediately, so nothing is lost.

## 6. Without CMake (plain g++)

```
g++ -std=c++17 -Wall -Wextra -Ibackend/include -Ithird_party -D_WIN32_WINNT=0x0A00 ^
    backend/src/main.cpp backend/src/app/Application.cpp backend/src/api/ApiServer.cpp ^
    backend/src/persistence/StaticDataLoader.cpp backend/src/persistence/StateStore.cpp ^
    backend/src/domain/Emergency.cpp backend/src/domain/Ambulance.cpp backend/src/core/EmergencyPriorityQueue.cpp ^
    backend/src/core/Graph.cpp backend/src/core/Dijkstra.cpp backend/src/core/VertexMinHeap.cpp backend/src/core/Traffic.cpp ^
    backend/src/services/DispatchManager.cpp ^
    -lws2_32 -lwsock32 -o resq_server.exe
```
(`^` continues a line in cmd.exe; in PowerShell use a backtick instead, or put it on one line.)

## 7. Trying the API from PowerShell

```
Invoke-RestMethod http://127.0.0.1:8080/api/dashboard
Invoke-RestMethod -Method Post http://127.0.0.1:8080/api/emergencies -ContentType 'application/json' `
  -Body '{"locationId":"N14","description":"Simulated road accident","priority":"High"}'
curl.exe -X POST http://127.0.0.1:8080/api/dispatch/recommend -H "Content-Type: application/json" -d "{}"
```
(`curl` without `.exe` is a PowerShell alias for something else. Use `curl.exe`.)

## 8. Common problems

| Message | Fix |
|---|---|
| `Cannot start ResQ: Cannot open data file ...` | Run from the project folder, or pass `--data <folder>` |
| `Cannot listen on 127.0.0.1:8080` | The port is in use: `--port 8081` |
| `undefined reference to WSAStartup` | Add `-lws2_32 -lwsock32` |
| `cpp-httplib doesn't support Windows 8 or lower` | Add `-D_WIN32_WINNT=0x0A00` (CMake does this already) |
| `'filesystem' file not found` | GCC is too old; install the UCRT64 GCC from MSYS2 |

## 9. Frontend

The frontend needs no build step. Start `resq_server` from the project folder and open http://127.0.0.1:8080/ .
Optional real map: see `frontend/vendor/leaflet/README.txt`. Browser tests (optional, needs Node.js 18+ and Playwright):
see `docs/architecture/FRONTEND.md`.
