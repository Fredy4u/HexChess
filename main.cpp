#include <iostream>
#include <cstdlib>
#include <ctime>
#include <vector>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <queue>

using namespace std;

namespace hex {

constexpr int kBoardSize = 11;
constexpr int kExpansionThreshold = 60;
constexpr double kExploration = 0.6;
constexpr double kTimeLimit = 0.96;


struct Position {
    int x, y;
};

class Bot {
public:
    int run();

private:
    bool isFirstPlayer = false;     // true为红方（连接上下边界），false为蓝方（连接左右边界）
    int board[kBoardSize][kBoardSize] = {};  // 我方 1，对方 -1，无子0
    int dx[6] = {-1, -1, 0, 1, 1, 0}, dy[6] = {0, 1, 1, 0, -1, -1};  // 方向向量


    int simulations = 0;

    class MCTNode {
    public:
        MCTNode(Bot&, int[][kBoardSize], Position, MCTNode*);
        ~MCTNode() { for (auto* child : children) delete child; }
        MCTNode(const MCTNode&) = delete;
        MCTNode& operator=(const MCTNode&) = delete;
        MCTNode* selectChild();
        void expand();
        void rollout();
        Position bestMove();

        vector<MCTNode*>& childrenView();
        double& visits();

    private:
        void backpropagate(int);
        int availableMoves(int avail_x[], int avail_y[]);
        void copyBoard(int [][kBoardSize]);
        void updateUcb();
        bool redHasWon(int board[][kBoardSize]);

        Bot& bot;
        MCTNode* parent;
        vector<MCTNode*> children;
        Position decision;
        int boardSnapshot[kBoardSize][kBoardSize];  //每个节点存一个棋盘
        double wins;  //ucb v
        double visitCount;     //ucb visitCount;
        double ucb;
    };

    bool avail(int x, int y) const;
    Position chooseHeuristicMove(int n, int x, int y) const;
};


vector<Bot::MCTNode*>& Bot::MCTNode::childrenView() {
    return this->children;
}

double& Bot::MCTNode::visits() {
    return this->visitCount;
}

Bot::MCTNode::MCTNode(Bot& owner, int b[][kBoardSize], Position pos, MCTNode* p)
    :bot(owner), parent(p), decision(pos), wins(0), visitCount(0), ucb(INT_MAX) {
    memcpy(boardSnapshot, b, sizeof(int) * kBoardSize * kBoardSize);
}

// 扩展（模拟走子）
// 在该棋盘状态下随机走子，填满棋盘后判断胜负，反向更新参数
void Bot::MCTNode::rollout()
{
    int copy[kBoardSize][kBoardSize];
    copyBoard(copy);

    int avail_x[kBoardSize * kBoardSize], avail_y[kBoardSize * kBoardSize];
    int cnt = availableMoves(avail_x, avail_y);

    // Preserve the original rollout policy: the opponent moves first.
    int turn = -1;
    while(cnt){
        int rand_pos = rand() % cnt;
        int select_x = avail_x[rand_pos];
        int select_y = avail_y[rand_pos];

        copy[select_x][select_y] = turn;
        turn = -turn;

        swap(avail_x[cnt - 1], avail_x[rand_pos]);
        swap(avail_y[cnt - 1], avail_y[rand_pos]);

        cnt--;
    }

    bool redWin = redHasWon(copy);
    int score = (redWin ^ bot.isFirstPlayer) ? 0 : 1;   // redWin和isFirstPlayer相同表示我方胜出

    backpropagate(score);
}

// 将结果反向传播，更新参数
void Bot::MCTNode::backpropagate(int v)
{
    bot.simulations++;
    MCTNode* node=this;
    while(node){
        node->wins+=v;
        node->visitCount++;
        node=node->parent;
    }
}

// 判断先手（红方）是否获胜
bool Bot::MCTNode::redHasWon(int board[][kBoardSize])
{
    int redValue = bot.isFirstPlayer ? 1 : -1;   // 判断红方是board[][]中值为1的点还是-1的点

    bool st[kBoardSize][kBoardSize] = {};
    queue<Position> q;
    for (int i = 0; i < kBoardSize; ++i)
        if (board[0][i] == redValue)
            q.push({0, i}), st[0][i] = true;

    while (!q.empty()) {
        auto t = q.front(); q.pop();
        int x = t.x, y = t.y;
        if (x == kBoardSize - 1) return true;
        for (int i = 0; i < 6; ++i) {
            int a = x + bot.dx[i], b = y + bot.dy[i];
            if (a < 0 || a >= kBoardSize || b < 0 || b >= kBoardSize || st[a][b]) continue;
            if (board[a][b] != redValue) continue;
            q.push({a, b});
            st[a][b] = true;
        }
    }

    return false;
}



void Bot::MCTNode::expand()
{
    int avail_x[kBoardSize * kBoardSize], avail_y[kBoardSize * kBoardSize];
    int cnt = availableMoves(avail_x, avail_y);

    for(int i = 0; i < cnt; i++){
        int x = avail_x[i], y = avail_y[i];
        MCTNode* c = new MCTNode(bot, boardSnapshot, {x, y}, this);
        // Preserve the original expansion policy at every depth.
        c->boardSnapshot[x][y] = 1;
        children.push_back(c);
    }
    if (cnt == 0) { rollout(); return; }
    int k = rand()%cnt;
    children[k]->rollout();
}

// 返回 UCB 最大的孩子节点
Bot::MCTNode* Bot::MCTNode::selectChild()
{
    for (auto &child : this->children)
        if (child->visits() != 0)
            child->updateUcb();

    MCTNode* maxUCBChild = children[0];
    for (auto &child : this->children)
        if (child->ucb > maxUCBChild->ucb)
            maxUCBChild = child;

    return maxUCBChild;
}

// 得到当前棋局可走的合法位置表， 并返回个数
int Bot::MCTNode::availableMoves(int avail_x[], int avail_y[])
{
    int cnt = 0;
    for (int i = 0; i < kBoardSize; i++)
        for (int j = 0; j < kBoardSize; j++)
            if (boardSnapshot[i][j] == 0) {
                avail_x[cnt] = i;
                avail_y[cnt] = j;
                cnt++;
            }
    return cnt;
}

void Bot::MCTNode::copyBoard(int copy[][kBoardSize]) {
    memcpy(copy, boardSnapshot, sizeof(int) * kBoardSize * kBoardSize);
}

void Bot::MCTNode::updateUcb() {
    this->ucb = wins / visitCount + kExploration * sqrt(log(bot.simulations) / visitCount);
}


Position Bot::MCTNode::bestMove()
{
    if (children.empty()) {
        int xs[kBoardSize * kBoardSize], ys[kBoardSize * kBoardSize];
        return availableMoves(xs, ys) ? Position{xs[0], ys[0]} : Position{-1, -1};
    }
    MCTNode* optimalChild = children[0];
    for (auto &child : children)
        if (child->visitCount > optimalChild->visitCount)
            optimalChild = child;

    return optimalChild->decision;
}

bool Bot::avail(int x, int y) const {
    if (x >= 0 && x < kBoardSize && y >= 0 && y < kBoardSize && !board[x][y]) return true;
    return false;
}

Position Bot::chooseHeuristicMove(int n, int x, int y) const {
    if (!isFirstPlayer && n == 1) return {7, 3};

    if (isFirstPlayer)
    {
        if (x == 1 && y == 8 && board[2][8] == 1 && avail(0, 10) && avail(1, 9) && avail(1, 10))
            return {1, 9};

        if (x == 9 && y == 2 && board[8][2] == 1 && avail(9, 0) && avail(9, 1) && avail(10, 0))
            return {9, 1};

        if (y == kBoardSize - 3 && x != 0) {
            int attack = 0;
            attack=attack-board[x][y-1]-board[x+1][y-1]-board[x+1][y-2];
            if (!board[x][y + 1] && !board[x - 1][y + 1] && !board[x - 1][y + 2] && attack >= 1)
                return {x - 1, y + 2};
        }
        if (y == 2 && x != kBoardSize - 1) {
            int attack = 0;
            attack=attack-board[x][y+1]-board[x-1][y+1]-board[x-1][y+2];
            if (!board[x][y - 1] && !board[x + 1][y - 1] && !board[x + 1][y - 2]&& attack >= 1)
                return {x + 1, y - 2};
        }

        if (y == kBoardSize - 4 && x != 0 && x != 1)
        {
            int point = 0;
            point += board[x][y - 1] + board[x + 1][y + 1] + board[x + 1][y - 2];
            if (avail(x - 1, y + 1) && avail(x, y + 1) && avail(x - 1, y + 2)
            && avail(x - 1, y + 3) && avail(x - 2, y + 3) && point < 0)
                return {x - 1, y + 2};
        }

        if (y == 3 && x != kBoardSize - 1 && x != kBoardSize - 2)
        {
            int point = 0;
            point += board[x][y + 1] + board[x - 1][y + 1] + board[x - 1][y + 2];
            if (avail(x + 1, y - 1) && avail(x, y - 1) && avail(x + 1, y - 2)
            && avail(x + 1, y - 3) && avail(x + 2, y - 3) && point < 0)
                return {x + 1,y - 2};
        }

        //对方拦堵
        if (x == kBoardSize - 1 && y != kBoardSize - 1 && board[x - 2][y + 1] == 1)
        {
            if (avail(x, y - 1) && avail(x, y - 2) && avail(x - 1, y)
            && avail(x - 1, y - 1) && avail(x - 2, y))
                return {x - 1, y - 1};
        else if (avail(x, y + 1) && avail(x, y + 2) && avail(x - 1, y + 1)
            && avail(x - 1, y + 2), avail(x - 2, y + 2))
                return {x - 1, y + 2};
        }
        if (x == 0 && y != 0 && board[x + 2][y - 1] == 1)
        {
            if (avail(x, y - 1) && avail(x, y - 2) && avail(x + 1, y - 1)
            && avail(x + 1, y - 2) && avail(x + 2, y - 2))
                return {x + 1, y - 2};
        else if (avail(x, y + 1) && avail(x, y + 2) && avail(x + 1, y)
            && avail(x + 1, y + 1) && avail(x + 2, y))
                return {x + 1, y + 1};
        }
    }

    else
    {
        if (x == 2 && y == 9 && board[2][8] == 1 && avail(0, 10) && avail(1, 9) && avail(1, 10))
            return {1, 9};

        if (x == 8 && y == 1 && board[8][2] == 1 && avail(9, 0) && avail(9, 1) && avail(10, 0))
            return {9, 1};
        if (x == kBoardSize - 3 && y != 0){
            int attack = 0;
            attack=attack-board[x-1][y]-board[x-1][y+1]-board[x-2][y+1];
            if (!board[x + 1][y] && !board[x + 1][y - 1] && !board[x + 2][y - 1] && attack >= 1)
                return {x + 2, y - 1};
        }
        if (x == 2 && y != kBoardSize - 1){
            int attack = 0;
            attack=attack-board[x+1][y-1]-board[x+1][y]-board[x+2][y-1];
            if (!board[x - 1][y] && !board[x - 1][y + 1] && !board[x - 2][y + 1] && attack >= 1)
                return {x - 2, y + 1};
        }
        if (x == kBoardSize - 4 && y != 0 && y != -1)
        {
            int point = 0;
            point += board[x - 1][y] + board[x - 1][y + 1] + board[x - 2][y + 1];
            if (avail(x + 1, y - 1) && avail(x + 1, y) && avail(x + 2, y - 1)
            && avail(x + 3, y - 1) && avail(x + 3, y - 2) && point < 0)
                return {x + 2, y - 1};
        }

        if (x == 3 && y != kBoardSize - 1 && y != kBoardSize - 2)
        {
            int point = 0;
            point += board[x + 1][y] + board[x + 1][y - 1] + board[x + 2][y - 1];
            if (avail(x - 1, y + 1) && avail(x - 1, y) && avail(x - 2, y + 1)
            && avail(x - 3, y + 1) && avail(x - 3, y + 2) && point < 0)
                return {x - 2, y + 1};
        }

        //对方拦堵
        if (y == kBoardSize - 1 && x != kBoardSize - 1 && board[x + 1][y - 2] == 1)
        {
            if (avail(x, y - 1) && avail(x, y - 2) && avail(x - 1, y)
            && avail(x - 1, y - 1) && avail(x - 2, y))
                return {x - 1, y - 1};
        else if (avail(x + 1, y) && avail(x + 1, y - 1) && avail(x + 2, y)
            && avail(x + 2, y - 1), avail(x + 2, y - 2))
                return {x + 2, y - 1};
        }
        if (y == 0 && x != 0 && board[x - 1][y + 2] == 1)
        {
            if (avail(x - 1, y) && avail(x - 2, y) && avail(x - 1, y + 1)
            && avail(x - 2, y + 1) && avail(x + 3, y + 2))
                return {x - 2, y + 1};
        else if (avail(x, y + 1) && avail(x, y + 2) && avail(x + 1, y)
            && avail(x + 1, y + 1) && avail(x + 2, y))
                return {x + 1, y + 1};
        }
    }
    return {-1, -1};
}

int Bot::run()
{
#ifndef _BOTZONE_ONLINE
    freopen("in.txt", "r", stdin);
    freopen("out.txt", "w", stdout);
#endif // _BOTZONE_ONLINE

    const clock_t start = clock();
    const clock_t timeout = static_cast<clock_t>(kTimeLimit * CLOCKS_PER_SEC);
    int x, y, n;//记录目前棋盘有几个子
    //恢复目前的棋盘信息
    if (!(cin >> n) || n < 1) return 1;
    for (int i = 0; i < n - 1; i++){
        cin >> x >> y; if (x != -1) board[x][y] = -1;   //对方
        cin >> x >> y; if (x != -1) board[x][y] = 1;    //我方
    }
    cin >> x >> y;  if (x != -1) board[x][y] = -1;  //对方
    else {
        cout << 1 << ' ' << 2 << endl;          //限制先手
        return 0;
    }
    //此时board[][]里存储的就是当前棋盘的所有棋子信息,x和y存的是对方最近一步下的棋

    if(board[1][2] == 1) isFirstPlayer= true; // 我方为红方

    // 启发式规则
    Position herPos = chooseHeuristicMove(n, x, y);
    if (herPos.x != -1 && herPos.y != -1) {
        cout << herPos.x << ' ' << herPos.y << endl;
        return 0;
    }


    srand(time(0));
    MCTNode root(*this, board, {-1, -1}, nullptr);
    MCTNode* gameRoot = &root;

    // Monte Carlo Tree Search
    while(clock() - start < timeout)
    {
        MCTNode *curNode = gameRoot;
        while (curNode->childrenView().size() > 0) curNode = curNode->selectChild();
        if (curNode->visits() <= kExpansionThreshold) curNode->rollout();
        else curNode->expand();
    }

    Position bestAction= gameRoot->bestMove();
    cout << bestAction.x << ' ' << bestAction.y << endl;



    return 0;
}

} // namespace hex

int main() {
    hex::Bot bot;
    return bot.run();
}
