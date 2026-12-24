// LightExplorer 試作: 自動計測（1 つの設定についての計測手順と集計）
#pragma once
#include "common.h"
#include "mainwindow.h"

class Bench {
public:
    Bench(MainWindow* w, const Config& cfg);
    void Start(double startupMs, const MeasureResult& first);
    void OnMeasured(const MeasureResult& r);
    void OnTimer();

private:
    enum class Kind { Switch, Nav, Back, Forward, Up, Mem, Done };
    struct Step {
        Kind kind;
        int tab;
        std::wstring path;
        std::wstring phase;
        std::wstring label;
    };
    struct Rec {
        std::wstring phase;
        std::wstring label;
        bool isSwitch;
        MeasureResult r;
    };

    void BuildSteps();
    void AddNavSet(const std::wstring& phase);
    void Next(UINT delayMs);
    void RunCurrent();
    void Finish();
    std::wstring OutDir() const;

    MainWindow* w_;
    Config cfg_;
    std::vector<Step> steps_;
    size_t idx_ = 0;
    bool waiting_ = false;
    double startupMs_ = 0;
    bool startupOk_ = true;
    std::vector<Rec> recs_;
    std::vector<std::pair<std::wstring, MemInfo>> mems_;
    std::wstring csv_;
};
