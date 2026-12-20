# Contributing to ResQ

Thank you for your interest in ResQ.

ResQ is an educational C++17 project developed as a Data Structures and Algorithms semester project.

## Project Guidelines

- Keep the backend written in C++17.
- Preserve the separation between the DSA core, backend API and frontend.
- Prefer clear, readable code that is easy to maintain.
- Do not replace custom DSA implementations with standard-library shortcuts without a clear reason.
- Keep the educational simulation limitations documented.
- Avoid introducing real emergency-service claims or functionality that has not been implemented.

## Before Submitting Changes

1. Explain the purpose of your proposed change.
2. Keep changes focused and avoid unrelated modifications.
3. Build the project using CMake.
4. Run the available C++ tests using CTest.
5. Run frontend unit tests when frontend code changes.
6. Update relevant documentation when behaviour changes.

## Reporting Issues

When reporting a problem, include:

- A clear description of the issue.
- Steps to reproduce it.
- Expected behaviour.
- Actual behaviour.
- Relevant error messages or screenshots.

## Pull Requests

Pull requests should describe what changed, why it changed, and which tests were executed.

All contributions should preserve ResQ's purpose as an educational emergency-response simulation.