#include "edits.h"
#include <QDebug>
#include <cmath>

namespace
{
void check(bool condition)
{
    if (!condition)
        qFatal("Unexpected edit result");
}
} // namespace

int main()
{
    using namespace edits;
    Media m{"", {1920, 1080}, 12, 30, {"系统声音", "麦克风"}};
    Edit edit;
    edit.spans = {{0, 12}};
    check(!split(edit, {}, 0, m.fps));
    check(!split(edit, {}, 12, m.fps));
    check(split(edit, {}, 3, m.fps));
    check(split(edit, {-1, 1}, 7, m.fps));
    retime(edit, {-1, 1}, 2);
    check(length(edit) == 10 && toSource(edit, 4) == 5 && toProject(edit, 7) == 5);
    check(audioTrack(edit, 0).at(2).at == 5);
    edit.spans.removeAt(1);
    check(length(edit) == 8 && toSource(edit, 3) == 7 && toProject(edit, 6) == 3);
    check(toSource(edit, 8) == 12 && toSource(edit, 0) == 0);
    check(trimmed(edit, {-1, 1}, true, 4, m).start == 8);
    check(trimmed(edit, {}, false, 9, m).end == 7);
    detach(edit, 2);
    check(split(edit, {0, 0}, 2, m.fps));
    check(edit.audio[0][1].at == 2 && edit.audio[1].size() == 2);
    retime(edit, {0, 0}, .5);
    check(edit.audio[0][1].at == 4 && edit.audio[1][1].at == 3 && length(edit) == 8);
    edit.audio[0].removeAt(1);
    check(indexAt(edit.audio[0], 4.5) == -1 && indexAt(edit.audio[0], 5) == 1);
    auto clip = trimmed(edit, {0, 1}, true, 5.5, m);
    check(clip.at == 5.5 && clip.start == 7.5);
    retime(edit, {}, 2);
    check(length(edit) == 6.5 && audioTrack(edit, 1)[1].at == 3);
    check(split(edit, {}, .5, m.fps));
    check(edit.spans[1].speed == 2 && length(edit) == 6.5);
    check(playbackPlan(edit).spans.size() == 2 && edit.spans.size() == 3);
    check(!split(edit, {0, -1}, .5, m.fps));
    return 0;
}
