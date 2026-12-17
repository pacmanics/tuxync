#include "../src/layout.h"
#include "../src/motion.h"
#include <cstdlib>
void require(bool ok) {
    if (!ok)
        std::abort();
}
int main() {
    const QList<QRect> occupied{{10, 30, 200, 100}, {210, 130, 100, 100}};
    auto drag = [&](int x, int y) { return snapDisplay({x, y, 80, 60}, {500, 500}, occupied, 14); };
    require(drag(224, 36) == QPoint(210, 30));
    require(drag(225, 36) == QPoint(225, 36));
    require(drag(200, 50) == QPoint(210, 50));
    require(drag(50, 140) == QPoint(50, 130));
    require(drag(50, -34) == QPoint(50, -30));
    require(drag(-77, 33) == QPoint(-70, 30));
    for (int x = -110; x < 340; x += 3)
        for (int y = -80; y < 260; y += 3)
            require(fits(QRect(drag(x, y), QSize(80, 60)), occupied));
    PointerScale scale;
    scale.start({1920, 1080}, {4096, 2304});
    QPoint sum;
    for (int i = 0; i < 150; ++i)
        sum += scale.apply({1, -1});
    require(sum == QPoint(320, -320));
    scale.enter({1440, 2560});
    require(scale.apply({-30, 15}) == QPoint(-40, 20));
    scale.enter({1280, 720});
    require(scale.apply({1, 1}) == QPoint(1, 1));
    scale.clipped({1, 0});
    require(scale.apply({1, 1}) == QPoint(1, 0));
    scale.start({3840, 2160}, {1920, 1080});
    require(scale.apply({1, -1}) + scale.apply({1, -1}) == QPoint(1, -1));
    scale.enter({3840, 2160});
    require(scale.apply({-3, 7}) == QPoint(-3, 7));
    MotionTracker motion;
    motion.warp(100, {959, 539}, true);
    require(motion.sample(99, {1919, 325}).isNull());
    require(motion.sample(100, {959, 539}).isNull());
    require(motion.sample(101, {961, 540}) == QPoint(2, 1));
    motion.warp(103, {959, 539});
    require(motion.sample(102, {963, 541}) == QPoint(2, 1));
    require(motion.sample(102, {965, 541}) == QPoint(2, 0));
    require(motion.sample(104, {960, 537}) == QPoint(1, -2));
    QList<Monitor> m{{"local", "a", "A", {0, 0, 1920, 1080}, {0, 0, 1920, 1080}, true},
                     {"one", "b", "B", {0, 0, 2560, 1440}, {1920, 200, 1280, 720}, true},
                     {"two", "c", "C", {100, 0, 900, 1600}, {1920, 920, 900, 1600}, true}};
    require(neighbor(m, 0, {1919, 199}, {1, 0}, 0) == -1);
    require(neighbor(m, 0, {1919, 200}, {1, 0}, 0) == 1);
    require(neighbor(m, 0, {1919, 200}, {1, 0}, 8) == -1);
    require(neighbor(m, 1, {2000, 919}, {0, 1}, 0) == 2);
    require(neighbor(m, 2, {2100, 920}, {0, -1}, 0) == 1);
    require(m[1].translate({3199, 919}) == QPoint(2559, 1439));
    require(m[2].translate({1920, 921}) == QPoint(100, 1));
    m[1].online = false;
    require(neighbor(m, 0, {1919, 300}, {1, 0}, 0) == -1);
    m[1].online = true;
    m[1].area.translate(1, 0);
    require(neighbor(m, 0, {1919, 300}, {1, 0}, 0) == -1);
}
