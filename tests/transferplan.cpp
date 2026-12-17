#include "../src/transferplan.h"
#include <cstdlib>

static void require(bool valid) {
    if (!valid)
        std::abort();
}

int main() {
    QTemporaryDir root;
    require(root.isValid());
    QDir dir(root.path());
    require(dir.mkpath("a/empty") && dir.mkpath("b"));
    QFile f(dir.filePath("a/file"));
    require(f.open(QIODevice::WriteOnly) && f.write("abc") == 3);
    f.close();
    QStringList paths{dir.filePath("a"), dir.filePath("b")};
    require(TransferPlan::prepare(paths, "peer", false, false, false).jobs.empty());
    auto plan = TransferPlan::prepare(paths, "peer", false, false, true);
    require(plan.jobs.size() == 4 && plan.jobs[0].treeCount == 3 && plan.jobs[3].treeCount == 1);
    require(plan.jobs[2].total == 3 && plan.jobs[3].total == 0);
    auto paste = TransferPlan::prepare(paths, "peer", true, false, true);
    require(paste.jobs.size() == 4 && paste.jobs[0].pasteCount == 4 && paste.jobs[3].offset == 3);
    QFile source;
    bool checked = false;
    for (const auto &job : plan.jobs) {
        if (job.directory)
            continue;
        require(job.openSource(source) && job.unchanged(source));
        require(f.open(QIODevice::Append) && f.write("d") == 1);
        f.close();
        require(!job.unchanged(source));
        source.close();
        require(!job.openSource(source));
        require(f.rename(dir.filePath("other")) && f.link(job.path));
        require(!job.openSource(source));
        checked = true;
    }
    require(checked);
}
