"""Referee paired, fixed-C2 Hex matches between two external bots."""

import argparse
from collections import deque
import json
from pathlib import Path
import random
import subprocess
from tempfile import TemporaryDirectory
import time


SIZE = 11
OPENING = (1, 2)
NO_MOVE = (-1, -1)
RED, BLUE = "red", "blue"
NEIGHBORS = ((-1, 0), (-1, 1), (0, 1), (1, 0), (1, -1), (0, -1))
LATEST_RECORDS = Path(__file__).resolve().parent.parent / "test" / "latest-match.jsonl"


def connected(board, side):
    axis = 0 if side == RED else 1
    seen = {move for move, color in board.items() if move[axis] == 0 and color == side}
    queue = deque(seen)
    while queue:
        x, y = move = queue.popleft()
        if move[axis] == SIZE - 1:
            return True
        for dx, dy in NEIGHBORS:
            neighbor = (x + dx, y + dy)
            if board.get(neighbor) == side and neighbor not in seen:
                seen.add(neighbor)
                queue.append(neighbor)
    return False


def protocol(moves, side):
    history = [NO_MOVE, *moves] if side == RED else moves
    lines = [str((len(history) + 1) // 2), *(f"{x} {y}" for x, y in history)]
    return "\n".join(lines) + "\n"


def ask_bot(command, moves, side, seed, timeout):
    argv = [arg.replace("{seed}", str(seed)) for arg in command]
    result = subprocess.run(
        argv, input=protocol(moves, side), text=True, capture_output=True,
        timeout=timeout,
    )
    if result.returncode != 0:
        raise ValueError(f"exit {result.returncode}; stderr={result.stderr.strip()!r}")
    tokens = result.stdout.split()
    if len(tokens) != 2:
        raise ValueError(f"expected two coordinates; stdout={result.stdout!r}")
    return tuple(map(int, tokens))


def play(candidate, opponent, candidate_side, pair_seed, timeout):
    commands = {candidate_side: candidate}
    commands[BLUE if candidate_side == RED else RED] = opponent
    # Associate the paired streams with the engines so they follow the color swap.
    rngs = {candidate_side: random.Random(pair_seed)}
    rngs[BLUE if candidate_side == RED else RED] = random.Random(pair_seed ^ 0x9E3779B9)
    board = {}
    moves = []
    peak_ms = {"candidate": 0.0, "opponent": 0.0}
    for ply in range(SIZE * SIZE):
        side = RED if ply % 2 == 0 else BLUE
        label = "candidate" if side == candidate_side else "opponent"
        seed = rngs[side].getrandbits(32)
        start = time.perf_counter()
        try:
            move = ask_bot(commands[side], moves, side, seed, timeout)
            if not all(0 <= coordinate < SIZE for coordinate in move) or move in board:
                raise ValueError(f"illegal move {move}")
            if ply == 0 and move != OPENING:
                raise ValueError(f"expected C2 opening {OPENING}; got {move}")
        except (ValueError, OSError, subprocess.TimeoutExpired) as error:
            raise RuntimeError(
                f"seed {pair_seed}, candidate {candidate_side}, ply {ply + 1}, "
                f"{label} playing {side}: {error}; history={moves}"
            ) from error
        peak_ms[label] = max(peak_ms[label], (time.perf_counter() - start) * 1000)
        board[move] = side
        moves.append(move)
        if connected(board, side):
            return {"seed": pair_seed, "candidate_side": candidate_side, "winner": side,
                    "moves": moves, "max_turn_ms": peak_ms}
    raise RuntimeError("The full board has no winner")


def paired_interval(scores, seed):
    if len(scores) < 2:
        return None
    rng = random.Random(seed)
    samples = sorted(
        sum(rng.choices(scores, k=len(scores))) / len(scores) for _ in range(10000)
    )
    return [samples[250], samples[9749]]


def executable(path, arguments):
    return [str(path.resolve(strict=True)), *arguments]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--candidate", required=True, type=Path)
    parser.add_argument("--opponent", required=True, type=Path)
    parser.add_argument("--candidate-arg", action="append", default=[], help="supports {seed}")
    parser.add_argument("--opponent-arg", action="append", default=[], help="supports {seed}")
    parser.add_argument("--pairs", type=int, default=100)
    parser.add_argument("--seed", type=int, required=True, help="master pairing seed")
    parser.add_argument("--timeout", type=float, default=2.0, help="wall seconds per subprocess")
    parser.add_argument("--records", type=Path, default=LATEST_RECORDS,
                        help="JSONL file replaced after a completed match (default: test/latest-match.jsonl)")
    args = parser.parse_args()
    if args.pairs < 1 or not 0 < args.timeout < float("inf"):
        parser.error("pairs and timeout must be positive and finite")
    wins = {RED: 0, BLUE: 0}
    peak_ms = {"candidate": 0.0, "opponent": 0.0}
    scores = []
    rng = random.Random(args.seed)
    try:
        candidate = executable(args.candidate, args.candidate_arg)
        opponent = executable(args.opponent, args.opponent_arg)
        args.records.parent.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=args.records.parent) as temp:
            pending = Path(temp) / args.records.name
            with pending.open("w", encoding="utf-8") as records:
                print(json.dumps({"candidate": candidate, "opponent": opponent,
                                  "seed": args.seed, "pairs": args.pairs,
                                  "timeout_seconds": args.timeout}), file=records)
                for pair in range(args.pairs):
                    seed = rng.getrandbits(32)
                    pair_wins = 0
                    for side in (RED, BLUE):
                        game = play(candidate, opponent, side, seed, args.timeout)
                        game["pair"] = pair + 1
                        print(json.dumps(game), file=records, flush=True)
                        won = game["winner"] == side
                        wins[side] += won
                        pair_wins += won
                        for player, elapsed in game["max_turn_ms"].items():
                            peak_ms[player] = max(peak_ms[player], elapsed)
                    scores.append(pair_wins / 2)
            pending.replace(args.records)
    except (RuntimeError, OSError) as error:
        parser.exit(1, f"{error}\n")

    print(json.dumps({
        "pairs": args.pairs,
        "wins": wins,
        "win_rate": sum(scores) / args.pairs,
        "red_win_rate": wins[RED] / args.pairs,
        "blue_win_rate": wins[BLUE] / args.pairs,
        "paired_bootstrap_95": paired_interval(scores, args.seed ^ 0x85EBCA6B),
        "max_turn_ms": peak_ms,
    }, indent=2))


if __name__ == "__main__":
    main()
