#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace hex {

constexpr int kBoardSize = 11;
constexpr int kCellCount = kBoardSize * kBoardSize;
constexpr int kDefaultTimeMs = 900;
constexpr std::size_t kMaxNodes = 150000;
constexpr double kExploration = 0.6;

using Clock = std::chrono::steady_clock;

enum class Color : std::uint8_t { Empty, Red, Blue };

Color other(Color side) {
    return side == Color::Red ? Color::Blue : Color::Red;
}

struct Position {
    int x, y;

    bool operator==(Position rhs) const { return x == rhs.x && y == rhs.y; }
    bool inBounds() const {
        return x >= 0 && x < kBoardSize && y >= 0 && y < kBoardSize;
    }
};

constexpr Position kNoMove{-1, -1};
constexpr Position kOpening{1, 2};

class Board {
public:
    using Cells = std::array<std::array<Color, kBoardSize>, kBoardSize>;
    using Moves = std::array<Position, kCellCount>;

    Color toMove() const { return toMove_; }
    Color winner() const { return winner_; }
    Color at(Position move) const { return cells_[move.x][move.y]; }
    const Cells& cells() const { return cells_; }

    bool play(Position move) {
        if (winner_ != Color::Empty || !move.inBounds() || at(move) != Color::Empty)
            return false;

        cells_[move.x][move.y] = toMove_;
        history_[ply_++] = static_cast<std::uint8_t>(move.x * kBoardSize + move.y);
        if (ply_ >= 2 * kBoardSize - 1 && connected(cells_, toMove_))
            winner_ = toMove_;
        toMove_ = other(toMove_);
        return true;
    }

    bool undo() {
        if (ply_ == 0) return false;
        const int cell = history_[--ply_];
        cells_[cell / kBoardSize][cell % kBoardSize] = Color::Empty;
        toMove_ = other(toMove_);
        winner_ = Color::Empty;  // Every legal move starts from a live board.
        return true;
    }

    std::uint64_t hash() const {
        std::uint64_t value = 14695981039346656037ULL;
        for (const auto& row : cells_)
            for (Color stone : row)
                value = (value ^ static_cast<unsigned>(stone)) * 1099511628211ULL;
        return (value ^ static_cast<unsigned>(toMove_)) * 1099511628211ULL;
    }

    int legalMoves(Moves& moves) const {
        if (winner_ != Color::Empty) return 0;
        int count = 0;
        for (int x = 0; x < kBoardSize; ++x)
            for (int y = 0; y < kBoardSize; ++y)
                if (cells_[x][y] == Color::Empty) moves[count++] = {x, y};
        return count;
    }

    static bool connected(const Cells& cells, Color side) {
        if (side == Color::Empty) return false;
        constexpr Position directions[] = {{-1, 0}, {-1, 1}, {0, 1},
                                           {1, 0}, {1, -1}, {0, -1}};
        std::array<std::array<bool, kBoardSize>, kBoardSize> seen{};
        Moves stack;
        int size = 0;
        for (int i = 0; i < kBoardSize; ++i) {
            const Position edge = side == Color::Red ? Position{0, i} : Position{i, 0};
            if (cells[edge.x][edge.y] == side) {
                seen[edge.x][edge.y] = true;
                stack[size++] = edge;
            }
        }
        while (size > 0) {
            const auto cell = stack[--size];
            if ((side == Color::Red ? cell.x : cell.y) == kBoardSize - 1) return true;
            for (const auto offset : directions) {
                const Position next{cell.x + offset.x, cell.y + offset.y};
                if (next.inBounds() && !seen[next.x][next.y] && cells[next.x][next.y] == side) {
                    seen[next.x][next.y] = true;
                    stack[size++] = next;
                }
            }
        }
        return false;
    }

private:
    Cells cells_{};
    std::array<std::uint8_t, kCellCount> history_{};
    int ply_ = 0;
    Color toMove_ = Color::Red;
    Color winner_ = Color::Empty;
};

struct SearchOptions {
    std::uint32_t seed = static_cast<std::uint32_t>(Clock::now().time_since_epoch().count());
    std::uint64_t simulations = std::numeric_limits<std::uint64_t>::max();
    Clock::time_point deadline = Clock::time_point::max();
};

struct SearchResult {
    Position move = kNoMove;
    std::uint64_t simulations = 0;
    std::uint64_t rolloutMoves = 0;
    std::size_t nodes = 0;
};

struct MCTNode {
    Board board;
    Position move = kNoMove;
    std::uint64_t visits = 0;
    std::uint64_t rootWins = 0;
    std::vector<Position> unexpanded;
    std::vector<std::unique_ptr<MCTNode>> children;
};

class MctsSearch {
public:
    explicit MctsSearch(SearchOptions options) : options_(options), random_(options.seed) {}

    SearchResult run(const Board& board) {
        SearchResult result;
        Board::Moves legal;
        if (board.legalMoves(legal) == 0) return result;

        result.move = legal[0];
        result.nodes = 1;
        MCTNode root;
        root.board = board;
        const Color rootSide = board.toMove();

        while (root.visits < options_.simulations && result.nodes < kMaxNodes &&
               Clock::now() < options_.deadline) {
            simulate(root, rootSide, result);
        }
        result.simulations = root.visits;
        const MCTNode* best = nullptr;
        for (const auto& child : root.children)
            if (!best || child->visits > best->visits) best = child.get();
        if (best) result.move = best->move;
        return result;
    }

    static MCTNode& selectChild(MCTNode& parent, Color rootSide) {
        const bool rootTurn = parent.board.toMove() == rootSide;
        const double logVisits = std::log(static_cast<double>(parent.visits));
        MCTNode* best = nullptr;
        double bestScore = -std::numeric_limits<double>::infinity();
        for (const auto& child : parent.children) {
            const double q = static_cast<double>(child->rootWins) / child->visits;
            const double score = (rootTurn ? q : 1.0 - q) +
                                 kExploration * std::sqrt(logVisits / child->visits);
            if (score > bestScore) {
                best = child.get();
                bestScore = score;
            }
        }
        return *best;
    }

    Color rollout(const Board& board, std::uint64_t& rolloutMoves) {
        if (board.winner() != Color::Empty) return board.winner();

        auto cells = board.cells();
        Board::Moves legal;
        int count = board.legalMoves(legal);
        rolloutMoves += count;
        Color turn = board.toMove();
        // A connection survives every later placement, so filling the board
        // gives the same winner as stopping this random sequence at its first win.
        while (count > 0) {
            const Position move = drawMove(legal, count);
            cells[move.x][move.y] = turn;
            turn = other(turn);
        }
        return Board::connected(cells, Color::Red) ? Color::Red : Color::Blue;
    }

private:
    template <typename Moves>
    Position drawMove(Moves& moves, int& count) {
        const int index = std::uniform_int_distribution<int>(0, count - 1)(random_);
        const Position move = moves[index];
        moves[index] = moves[--count];
        return move;
    }

    MCTNode& expand(MCTNode& node) {
        auto child = std::make_unique<MCTNode>();
        child->board = node.board;
        int count = static_cast<int>(node.unexpanded.size());
        child->move = drawMove(node.unexpanded, count);
        node.unexpanded.pop_back();
        child->board.play(child->move);
        node.children.push_back(std::move(child));
        return *node.children.back();
    }

    void simulate(MCTNode& root, Color rootSide, SearchResult& result) {
        std::array<MCTNode*, kCellCount + 1> path;
        int length = 0;
        MCTNode* node = &root;
        path[length++] = node;
        while (node->board.winner() == Color::Empty) {
            if (node->children.empty()) {
                Board::Moves legal;
                const int count = node->board.legalMoves(legal);
                if (count == 0) break;
                node->unexpanded.assign(legal.begin(), legal.begin() + count);
            }
            if (!node->unexpanded.empty()) {
                node = &expand(*node);
                path[length++] = node;
                ++result.nodes;
                break;
            }
            node = &selectChild(*node, rootSide);
            path[length++] = node;
        }

        const bool rootWon = rollout(node->board, result.rolloutMoves) == rootSide;
        while (length > 0) {
            auto& visited = *path[--length];
            ++visited.visits;
            visited.rootWins += rootWon;
        }
    }

    SearchOptions options_;
    std::mt19937 random_;
};

struct History {
    Board board;
    Color botSide = Color::Empty;
};

bool readHistory(std::istream& input, History& history) {
    int round;
    Position move;
    if (!(input >> round >> move.x >> move.y) || round < 1 || round > kCellCount / 2 + 1)
        return false;

    history.botSide = move == kNoMove ? Color::Red : Color::Blue;
    if (history.botSide == Color::Red && round == 1) return true;
    if (history.botSide == Color::Blue &&
        (!(move == kOpening) || !history.board.play(move))) return false;

    for (int i = 1; i < 2 * round - 1; ++i) {
        if (!(input >> move.x >> move.y)) return false;
        if (i == 1 && history.botSide == Color::Red && !(move == kOpening)) return false;
        if (!history.board.play(move)) return false;
    }
    return history.board.toMove() == history.botSide;
}

class Bot {
public:
    int run(int argc, char** argv) {
        const auto start = Clock::now();
        SearchOptions options;
        int timeMs = kDefaultTimeMs;
        bool timeGiven = false;
        bool simulationsGiven = false;
        bool stats = false;

        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--stats") {
                stats = true;
                continue;
            }
            std::uint64_t value;
            if (++i == argc || !readNumber(argv[i], value)) return usage();
            if (arg == "--seed" && value <= std::numeric_limits<std::uint32_t>::max()) {
                options.seed = static_cast<std::uint32_t>(value);
            } else if (arg == "--simulations") {
                options.simulations = value;
                simulationsGiven = true;
            } else if (arg == "--time-ms" && value <= std::numeric_limits<int>::max()) {
                timeMs = static_cast<int>(value);
                timeGiven = true;
            } else {
                return usage();
            }
        }
        if (timeGiven || !simulationsGiven)
            options.deadline = start + std::chrono::milliseconds(timeMs);

#ifndef _BOTZONE_ONLINE
        if (!std::freopen("in.txt", "r", stdin) || !std::freopen("out.txt", "w", stdout))
            return 1;
#endif

        History history;
        if (!readHistory(std::cin, history)) return 1;

        SearchResult result;
        if (history.botSide == Color::Red && history.board.at(kOpening) == Color::Empty) {
            result.move = kOpening;
        } else {
            result = MctsSearch(options).run(history.board);
        }
        std::cout << result.move.x << ' ' << result.move.y << std::endl;
        if (stats) {
            const double elapsed = std::chrono::duration<double, std::milli>(
                Clock::now() - start).count();
            std::cerr << "{\"seed\":" << options.seed
                      << ",\"simulations\":" << result.simulations
                      << ",\"rollout_moves\":" << result.rolloutMoves
                      << ",\"nodes\":" << result.nodes
                      << ",\"elapsed_ms\":" << elapsed << "}\n";
        }
        return 0;
    }

private:
    static bool readNumber(const std::string& text, std::uint64_t& value) {
        if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
            return false;
        value = 0;
        for (char ch : text) {
            const unsigned digit = ch - '0';
            if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10)
                return false;
            value = value * 10 + digit;
        }
        return true;
    }

    static int usage() {
        std::cerr << "Usage: hexbot [--seed N] [--simulations N] [--time-ms N] [--stats]\n";
        return 1;
    }
};

}  // namespace hex

#ifndef HEX_NO_MAIN
int main(int argc, char** argv) {
    return hex::Bot().run(argc, argv);
}
#endif
