# River and Stones - Web Server

Multi-player web-based game server for the River and Stones assignment.

## Overview

This project implements an AI agent for **Stones and Rivers**, a strategy board game in which players move stones across the board and use the river network to navigate, position pieces, and reach scoring areas.

The agent uses a **C++ heuristic evaluation function** to assess board positions and guide its decisions. Its evaluation considers factors such as stone advancement and positioning, access to scoring areas, river mobility and flow, and the formation of stones on the board.

Rather than applying a fixed evaluation throughout the game, the agent uses **game-stage-dependent evaluation weights**, adapting the relative importance of these strategic factors as the game progresses.

The project also includes the supporting Python game framework and the integration needed to run the C++ agent within the game environment.


## Quick Start

### 1. Start the Server

```bash
bash start_server.sh [port]
```

Default port is 8080.

### 2. Connect Bots

In separate terminals:

```bash
# Circle bot
python bot_client.py circle 8080

# Square bot
python bot_client.py square 8080
```

### 3. View Game

Open browser: `http://localhost:8080`

## Board Sizes

The game supports three board sizes:
- **Small**: 13×12 (12 pieces per player)
- **Medium**: 15×14 (14 pieces per player)  
- **Large**: 17×16 (16 pieces per player)

Configure via command line:
```bash
python gameEngine.py --board-size medium
```

## Dependencies

Install via:
```bash
pip install -r web_requirements.txt
```

Required:
- Flask 3.1.2
- Flask-SocketIO 5.5.1
- requests 2.32.3
- pygame 2.6.1

## Files

- `web_server.py` - Flask web server with game coordination
- `bot_client.py` - Bot client for connecting AI agents
- `gameEngine.py` - Core game logic and rules
- `agent.py` - Agent interface
- `student_agent.py` - Student-implemented strategy
- `templates/index.html` - Web interface
- `start_server.sh` - Server startup script
- `web_requirements.txt` - Python dependencies

## Bot Strategies

```bash
# Random strategy (default)
python bot_client.py circle 8080 --strategy random

# Student strategy
python bot_client.py square 8080 --strategy student
```

## Troubleshooting

**Port already in use:**
```bash
lsof -i :8080 | grep LISTEN | awk '{print $2}' | xargs kill -9
```

# Custom README additions
To compile the C++ file, run:
```bash
g++ -O3 -Wall -shared -std=c++17 -fPIC   $(python3 -m pybind11 --includes)   student_agent.cpp   -o student_agent_module$(python3-config --extension-suffix)
```

