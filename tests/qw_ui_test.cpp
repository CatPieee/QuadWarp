// QuadWarp —— 界面模型回归测试（不开窗口）
//
// 验证三个前端共用的那层逻辑：载入自动识别、点四下、激活首击不落点、
// 回车变正、导出文件名带「_校正」。可在 CI 的任何平台上跑，不需要显示器。
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "qw_core.h"
#include "qw_io.h"
#include "qw_i18n.h"
#include "qw_ui_model.h"

namespace fs = std::filesystem;

static int gFails = 0;

static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++gFails;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("用法: qw_ui_test <样张图片>\n");
        return 2;
    }
    const char* sample = argv[1];
    if (!fs::exists(sample)) {
        printf("找不到样张: %s\n", sample);
        return 2;
    }

    qwSetLanguage(QW_LANG_ZH);   // CI 的 LANG 是英文，断言按中文来

    QwUi ui;
    ui.resize(1240, 840);

    // 1. 载入后自动识别出四个点
    std::string err;
    bool loaded = ui.loadFile(sample, err);
    check(loaded, "载入样张");
    check(ui.pointCount() == 4, "载入后自动识别出四个点");

    // 2. 窗口激活那一击不落点
    int before = ui.pointCount();
    ui.key(QW_KEY_R, false);                       // 先清空
    check(ui.pointCount() == 0, "R 键清空点位");
    ui.suppressNextClick();
    ui.mouseDown(500, 400, false, false);
    ui.mouseUp(500, 400);
    check(ui.pointCount() == 0, "激活窗口的第一下点击不落点");

    // 3. 手动点四下
    const float pts[4][2] = {{220, 240}, {700, 200}, {740, 700}, {180, 720}};
    for (auto& p : pts) {
        ui.mouseDown(p[0], p[1], false, false);
        ui.mouseUp(p[0], p[1]);
    }
    check(ui.pointCount() == 4, "手动点出四个角");

    // 4. 回车变正 + 默认文件名
    std::string saved;
    bool ok = ui.applyWarp(saved, err);
    check(ok, "回车变正成功");
    if (!ok) printf("     错误: %s\n", err.c_str());
    check(!saved.empty() && fs::exists(fs::u8path(saved)), "生成了输出文件");
    check(saved.find("_校正") != std::string::npos, "输出文件名带「_校正」");

    if (!saved.empty() && fs::exists(fs::u8path(saved))) {
        // 输出尺寸应当和根据四边形估算的一致
        Img out = loadImageFile(saved.c_str());
        check(out.ok(), "输出文件能读回来");
        if (out.ok()) {
            fs::remove(saved);   // 尺寸核对完就删掉，别留在 examples 目录里
            printf("     输出 %d × %d\n", out.w, out.h);
            check(out.w > 100 && out.h > 100, "输出尺寸合理");
        }
    }

    // 5. 少于四个点不允许变正
    ui.key(QW_KEY_R, false);
    std::string p2, e2;
    check(!ui.applyWarp(p2, e2), "不足四个点时不导出");

    // 6. 新建任务清空一切
    ui.newTask();
    check(!ui.hasImage() && ui.pointCount() == 0, "新建任务后状态干净");

    printf("\n%s\n", gFails == 0 ? "界面模型测试全部通过" : "有失败项");
    return gFails == 0 ? 0 : 1;
}
