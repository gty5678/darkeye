// Acquisition-only fixed fixture. Uses public DvdSceneWidget APIs that exist
// unchanged at parent 16556280 and the candidate commit, so the same source can
// be compiled against either tree to produce schema-v2 baseline/candidate JSON.
#include "dvd_scene/DvdSceneWidget.h"
#include "dvd_scene/DvdModelAsset.h"
#include "render3d/GltfLoader.h"
#include "BuildIdentity.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <functional>
#include <tuple>
#include <vector>

using namespace darkeye::dvd_scene;
using namespace darkeye::render3d;

namespace {
QString processText(const QString &program, const QStringList &arguments)
{
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForFinished(3000)) {
        process.kill();
        process.waitForFinished(500);
        return {};
    }
    return QString::fromLocal8Bit(process.readAllStandardOutput());
}

QString queryGpuName()
{
#if defined(Q_OS_MACOS)
    const auto output = processText(QStringLiteral("system_profiler"),
        {QStringLiteral("SPDisplaysDataType")});
    for (const auto &line : output.split(QLatin1Char('\n'))) {
        const auto trimmed = line.trimmed();
        for (const auto &key : {QStringLiteral("Chipset Model:"),
                                QStringLiteral("Type:"), QStringLiteral("Chipset Model")}) {
            if (trimmed.startsWith(key)) {
                const auto value = trimmed.mid(key.size()).trimmed();
                if (!value.isEmpty()) return value;
            }
        }
    }
#elif defined(Q_OS_WIN)
    const auto output = processText(QStringLiteral("powershell"),
        {QStringLiteral("-NoProfile"), QStringLiteral("-Command"),
         QStringLiteral("(Get-CimInstance Win32_VideoController | Select-Object -First 1 -ExpandProperty Name)")});
    const auto trimmed = output.trimmed();
    if (!trimmed.isEmpty()) return trimmed;
#endif
    return {};
}

void waitEventsMs(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
}

bool waitUntil(const std::function<bool()> &predicate, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) waitEventsMs(10);
    return predicate();
}

QJsonValue percentileJson(std::vector<double> values, double fraction)
{
    if (values.empty()) return QJsonValue::Null;
    std::sort(values.begin(), values.end());
    const auto index = std::size_t(std::clamp(
        int(std::ceil(values.size() * fraction)) - 1, 0, int(values.size()) - 1));
    return values[index];
}

QString fileDigest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
}

QString stringDigest(const QString &value)
{
    return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QJsonArray vectorJson(const QVector3D &v)
{
    return QJsonArray{v.x(), v.y(), v.z()};
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("darkeye_render3d_fixed_fixture"));
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({QStringLiteral("output"), QStringLiteral("Schema v2 output JSON path."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("width"), QStringLiteral("Physical width."), QStringLiteral("px"), QStringLiteral("1280")});
    parser.addOption({QStringLiteral("height"), QStringLiteral("Physical height."), QStringLiteral("px"), QStringLiteral("720")});
    parser.addOption({QStringLiteral("theme"), QStringLiteral("light or dark."), QStringLiteral("name"), QStringLiteral("light")});
    parser.addOption({QStringLiteral("counts"), QStringLiteral("Comma-separated DVD counts."), QStringLiteral("list"), QStringLiteral("100")});
    parser.addOption({QStringLiteral("warmup-ms"), QStringLiteral("Warm-up ms per count."), QStringLiteral("ms"), QStringLiteral("2000")});
    parser.addOption({QStringLiteral("round-ms"), QStringLiteral("Measured ms per round."), QStringLiteral("ms"), QStringLiteral("10000")});
    parser.addOption({QStringLiteral("rounds"), QStringLiteral("Measured rounds per count."), QStringLiteral("n"), QStringLiteral("3")});
    parser.process(app);
    bool widthOk = false, heightOk = false, warmupOk = false, roundOk = false, roundsOk = false;
    const int width = parser.value(QStringLiteral("width")).toInt(&widthOk);
    const int height = parser.value(QStringLiteral("height")).toInt(&heightOk);
    const int warmupMs = parser.value(QStringLiteral("warmup-ms")).toInt(&warmupOk);
    const int roundMs = parser.value(QStringLiteral("round-ms")).toInt(&roundOk);
    const int rounds = parser.value(QStringLiteral("rounds")).toInt(&roundsOk);
    const QString theme = parser.value(QStringLiteral("theme")).toLower();
    const QString output = parser.value(QStringLiteral("output"));
    if (!widthOk || !heightOk || !warmupOk || !roundOk || !roundsOk
        || width < 64 || height < 64 || warmupMs < 0 || roundMs < 100 || rounds < 1 || rounds > 10
        || (theme != QStringLiteral("light") && theme != QStringLiteral("dark")) || output.isEmpty()) {
        return 2;
    }
    std::vector<int> counts;
    for (const auto &part : parser.value(QStringLiteral("counts")).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool ok = false;
        const int count = part.trimmed().toInt(&ok);
        if (!ok || count < 1 || count > 1000) return 2;
        counts.push_back(count);
    }
    if (counts.empty()) return 2;
    if (QFileInfo::exists(output)) {
        qCritical("Refusing to overwrite existing output: %s", qPrintable(output));
        return 3;
    }

    GltfLoader loader;
    const auto loaded = loadDvdModel(loader);
    if (!loaded) {
        qCritical("Cannot load DVD model: %s", qPrintable(loaded.error));
        return 2;
    }
    QTemporaryDir temp(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("fixed-fixture-XXXXXX")));
    if (!temp.isValid()) return 2;
    QStringList coverPaths;
    QJsonArray covers;
    for (int index = 0; index < 8; ++index) {
        QImage image(512, 320, QImage::Format_RGBA8888);
        image.fill(QColor::fromHsv((index * 43) % 360, 155, 185));
        QPainter painter(&image);
        painter.fillRect(246, 0, 20, 320, QColor(QStringLiteral("#17202f")));
        painter.setPen(Qt::white);
        painter.setFont(QFont(QStringLiteral("Arial"), 20, QFont::Bold));
        painter.drawText(QRect(0, 0, 245, 320), Qt::AlignCenter,
            QStringLiteral("DARKEYE\nFIXED %1\nTOP").arg(index + 1));
        painter.drawText(QRect(267, 0, 245, 320), Qt::AlignCenter,
            QStringLiteral("QRhi DVD\nARTIFACT %1\nTOP").arg(index + 1));
        painter.end();
        const auto name = QStringLiteral("fixed-cover-%1.png").arg(index);
        const auto path = temp.filePath(name);
        if (!image.save(path)) return 2;
        coverPaths.append(path);
        covers.append(QJsonObject{{QStringLiteral("name"), name},
            {QStringLiteral("sha256"), fileDigest(path)}, {QStringLiteral("exists"), true}});
    }
    QStringList coverTokens;
    for (const auto &entry : covers) {
        const auto object = entry.toObject();
        coverTokens.append(object.value(QStringLiteral("name")).toString()
            + QLatin1Char(':') + object.value(QStringLiteral("sha256")).toString());
    }
    QList<DvdItemViewModel> allItems;
    for (int index = 0; index < 1000; ++index) {
        DvdItemViewModel item;
        item.stableId = QStringLiteral("fixed-%1").arg(index + 1, 4, 10, QLatin1Char('0'));
        item.coverPath = coverPaths[index % coverPaths.size()];
        item.title = QStringLiteral("Fixed item %1").arg(index + 1);
        item.displayOrder = index;
        item.selected = false;
        item.hasLocalVideo = false;
        allItems.push_back(item);
    }

    DvdSceneWidget view;
    if (!view.setModel(loaded.asset)) { qCritical("setModel failed"); return 2; }
    auto *canvas = view.renderWidget();
    canvas->setSceneSampleCount(4);
    QString error;
    const auto hdrPath = theme == QStringLiteral("dark")
        ? QStringLiteral(":/fixed_fixture/fireplace_1k.hdr")
        : QStringLiteral(":/fixed_fixture/lebombo_1k.hdr");
    auto environment = EnvironmentMap::loadHdr(hdrPath, &error);
    if (!environment) {
        qCritical("Cannot load fixture HDR: %s", qPrintable(error));
        return 2;
    }
    canvas->setEnvironment(environment);
    LightingSettings lighting;
    lighting.environmentBackground = true;
    lighting.imageBasedLighting = true;
    lighting.ambientOcclusion = true;
    lighting.shadows = false; // production shelf default
    lighting.toneMapping = true;
    lighting.exposure = 0.95f;
    lighting.environmentIntensity = 0.86f;
    lighting.environmentRotation = 155.0f;
    lighting.keyLightDirection = {-0.62f, 0.78f, 1.12f};
    lighting.keyLightIntensity = 2.8f;
    lighting.aoRadius = 0.006f;
    lighting.aoStrength = 1.10f;
    lighting.stripLightPosition = {0.35f, 0.15f, 0.38f};
    lighting.stripLightHalfSize = {0.024f, 0.16f};
    lighting.stripLightRadiance = 2.6f;
    canvas->setLighting(lighting);
    view.setDarkTheme(theme == QStringLiteral("dark"));
    view.setMotionLevel(darkeye::motion::MotionLevel::Full);
    // Keep the acquisition window above other applications so macOS does not
    // treat it as occluded and throttle its display link mid-round.
    view.setWindowFlag(Qt::WindowStaysOnTopHint, true);
    const qreal initialDpr = view.devicePixelRatioF() > 0 ? view.devicePixelRatioF() : 1.0;
    view.resize(std::max(64, qRound(width / initialDpr)), std::max(64, qRound(height / initialDpr)));
    view.show();
    view.raise();
    view.activateWindow();
    if (!waitUntil([&] { return canvas->statistics().submittedFrames > 0; }, 5000)) {
        qCritical("no first frame; error=%s visible=%d size=%dx%d", qPrintable(canvas->lastError()),
            int(view.isVisible()), canvas->width(), canvas->height());
        return 2;
    }
    if (!waitUntil([&] {
            const auto size = canvas->statistics().pixelSize;
            return std::abs(size.width() - width) <= 2 && std::abs(size.height() - height) <= 2;
        }, 5000)) {
        // QRhiWidget may already match exactly; proceed with recorded actual size.
    }

    const auto sceneMeta = [&] {
        const auto camera = canvas->camera();
        return QJsonObject{
            {QStringLiteral("kind"), QStringLiteral("dvd-shelf-fixed-fixture")},
            {QStringLiteral("pose"), QStringLiteral("fixed-camera-indexed-shelf-bounce")},
            {QStringLiteral("datasetDigest"), stringDigest(coverTokens.join(QLatin1Char('|')))},
            {QStringLiteral("camera"), QJsonObject{{QStringLiteral("yaw"), camera.yaw},
                {QStringLiteral("pitch"), camera.pitch}, {QStringLiteral("distance"), camera.distance},
                {QStringLiteral("verticalFov"), camera.verticalFov},
                {QStringLiteral("target"), vectorJson(camera.target)}}},
            {QStringLiteral("coverCount"), covers.size()},
            {QStringLiteral("shellPreset"), QStringLiteral("original")},
            {QStringLiteral("theme"), theme},
            {QStringLiteral("motionLevel"), QStringLiteral("full")}};
    };
    const auto lightingJson = [&] {
        const auto current = canvas->lighting();
        return QJsonObject{
            {QStringLiteral("hdrBackground"), current.environmentBackground},
            {QStringLiteral("ibl"), current.imageBasedLighting},
            {QStringLiteral("ao"), current.ambientOcclusion},
            {QStringLiteral("shadows"), current.shadows},
            {QStringLiteral("toneMapping"), current.toneMapping},
            {QStringLiteral("exposure"), current.exposure},
            {QStringLiteral("environmentIntensity"), current.environmentIntensity},
            {QStringLiteral("environmentRotation"), current.environmentRotation},
            {QStringLiteral("environment"), QFileInfo(hdrPath).fileName()},
            {QStringLiteral("keyLightDirection"), vectorJson(current.keyLightDirection)},
            {QStringLiteral("keyLightIntensity"), current.keyLightIntensity},
            {QStringLiteral("keyLightCameraRelative"), current.keyLightCameraRelative},
            {QStringLiteral("aoRadius"), current.aoRadius},
            {QStringLiteral("aoStrength"), current.aoStrength},
            {QStringLiteral("transmissionPassLimit"), current.transmissionPassLimit},
            {QStringLiteral("stripLightPosition"), vectorJson(current.stripLightPosition)},
            {QStringLiteral("stripLightHalfSize"), QJsonArray{current.stripLightHalfSize.x(), current.stripLightHalfSize.y()}},
            {QStringLiteral("stripLightRadiance"), current.stripLightRadiance}};
    };

    QJsonArray measurements;
    QStringList invalidReasons;
    for (const int count : counts) {
        const int center = std::min(count / 2, 30);
        view.setItems(allItems.mid(0, count));
        view.scrollToIndex(center);
        waitUntil([&] { return view.pendingCovers() == 0; }, 15000);
        waitEventsMs(300);

        // Scroll driver: a small symmetric sweep around the fixed center pose.
        const auto runScroll = [&](int durationMs, bool measured) {
            view.raise();
            QElapsedTimer clock, tickClock;
            clock.start();
            tickClock.start();
            qint64 previousFrame = 0, previousTick = 0;
            std::vector<double> intervals, cpu, ticks;
            const auto connection = QObject::connect(canvas, &QRhiWidget::frameSubmitted, &view, [&] {
                const qint64 now = clock.nsecsElapsed();
                if (previousFrame) intervals.push_back(double(now - previousFrame) / 1e6);
                previousFrame = now;
                cpu.push_back(canvas->statistics().cpuFrameMs);
            });
            const quint64 startFrames = canvas->statistics().submittedFrames;
            view.scrollToIndex(center);
            int tickIndex = 0, direction = 1;
            quint64 steps = 0;
            QTimer driver;
            driver.setTimerType(Qt::PreciseTimer);
            driver.setInterval(65);
            QObject::connect(&driver, &QTimer::timeout, &view, [&] {
                const qint64 now = tickClock.nsecsElapsed();
                if (previousTick) ticks.push_back(double(now - previousTick) / 1e6);
                previousTick = now;
                if (tickIndex > 0 && tickIndex % 3 == 0) direction = -direction;
                view.scrollShelf(0.5f * direction);
                ++tickIndex;
                ++steps;
            });
            driver.start();
            QElapsedTimer elapsed;
            elapsed.start();
            while (elapsed.elapsed() < durationMs) waitEventsMs(5);
            driver.stop();
            QObject::disconnect(connection);
            const double duration = double(clock.nsecsElapsed()) / 1e9;
            const quint64 frames = canvas->statistics().submittedFrames - startFrames;
            QJsonObject round;
            round[QStringLiteral("round")] = 0;
            round[QStringLiteral("databaseIndex")] = count;
            round[QStringLiteral("durationSeconds")] = duration;
            round[QStringLiteral("frameSubmissions")] = double(frames);
            round[QStringLiteral("frameSubmissionHz")] = duration > 0 ? QJsonValue(double(frames) / duration) : QJsonValue::Null;
            round[QStringLiteral("interactionStepSamples")] = int(ticks.size());
            round[QStringLiteral("frameIntervalSamples")] = int(intervals.size());
            round[QStringLiteral("cpuSubmissionSamples")] = int(cpu.size());
            round[QStringLiteral("p50InteractionStepMs")] = percentileJson(ticks, 0.50);
            round[QStringLiteral("p95InteractionStepMs")] = percentileJson(ticks, 0.95);
            round[QStringLiteral("p50FrameIntervalMs")] = percentileJson(intervals, 0.50);
            round[QStringLiteral("p95FrameIntervalMs")] = percentileJson(intervals, 0.95);
            round[QStringLiteral("p50CpuSubmissionMs")] = percentileJson(cpu, 0.50);
            round[QStringLiteral("p95CpuSubmissionMs")] = percentileJson(cpu, 0.95);
            QJsonArray roundInvalid;
            if (duration <= 0) roundInvalid.append(QStringLiteral("non_positive_duration"));
            if (frames < 2) roundInvalid.append(QStringLiteral("too_few_frame_submissions"));
            if (cpu.empty()) roundInvalid.append(QStringLiteral("empty_cpu_submission_samples"));
            if (intervals.empty()) roundInvalid.append(QStringLiteral("empty_frame_interval_samples"));
            if (ticks.empty()) roundInvalid.append(QStringLiteral("empty_interaction_tick_samples"));
            if (steps < 1) roundInvalid.append(QStringLiteral("zero_interaction_steps"));
            round[QStringLiteral("valid")] = roundInvalid.isEmpty();
            round[QStringLiteral("invalidReasons")] = roundInvalid;
            return std::make_tuple(round, intervals, cpu, ticks, frames, steps, duration, roundInvalid, measured);
        };

        runScroll(warmupMs, false);
        QJsonArray roundResults;
        std::vector<double> allIntervals, allCpu, allTicks;
        quint64 totalFrames = 0, totalSteps = 0;
        double totalDuration = 0;
        for (int roundIndex = 0; roundIndex < rounds; ++roundIndex) {
            auto result = runScroll(roundMs, true);
            auto round = std::get<0>(result);
            round[QStringLiteral("round")] = roundResults.size();
            roundResults.append(round);
            const auto roundInvalid = std::get<7>(result);
            for (const auto &reason : roundInvalid)
                invalidReasons.append(QStringLiteral("count %1 round %2: %3")
                    .arg(count).arg(roundResults.size()).arg(reason.toString()));
            const auto &intervals = std::get<1>(result);
            const auto &cpu = std::get<2>(result);
            const auto &ticks = std::get<3>(result);
            allIntervals.insert(allIntervals.end(), intervals.begin(), intervals.end());
            allCpu.insert(allCpu.end(), cpu.begin(), cpu.end());
            allTicks.insert(allTicks.end(), ticks.begin(), ticks.end());
            totalFrames += std::get<4>(result);
            totalSteps += std::get<5>(result);
            totalDuration += std::get<6>(result);
        }
        const auto &stats = canvas->statistics();
        QJsonObject measurement;
        measurement[QStringLiteral("totalDvdCount")] = count;
        measurement[QStringLiteral("visibleDvdCount")] = view.visibleItemCount();
        measurement[QStringLiteral("pixelWidth")] = stats.pixelSize.width();
        measurement[QStringLiteral("pixelHeight")] = stats.pixelSize.height();
        measurement[QStringLiteral("dpr")] = canvas->devicePixelRatioF();
        measurement[QStringLiteral("samples")] = stats.samples;
        measurement[QStringLiteral("frameSubmissions")] = double(totalFrames);
        measurement[QStringLiteral("frameSubmissionHz")] = totalDuration > 0 ? QJsonValue(double(totalFrames) / totalDuration) : QJsonValue::Null;
        measurement[QStringLiteral("interactionStepSamples")] = int(allTicks.size());
        measurement[QStringLiteral("frameIntervalSamples")] = int(allIntervals.size());
        measurement[QStringLiteral("cpuSubmissionSamples")] = int(allCpu.size());
        measurement[QStringLiteral("p50InteractionStepMs")] = percentileJson(allTicks, 0.50);
        measurement[QStringLiteral("p95InteractionStepMs")] = percentileJson(allTicks, 0.95);
        measurement[QStringLiteral("p50FrameIntervalMs")] = percentileJson(allIntervals, 0.50);
        measurement[QStringLiteral("p95FrameIntervalMs")] = percentileJson(allIntervals, 0.95);
        measurement[QStringLiteral("p50CpuSubmissionMs")] = percentileJson(allCpu, 0.50);
        measurement[QStringLiteral("p95CpuSubmissionMs")] = percentileJson(allCpu, 0.95);
        measurement[QStringLiteral("processCpuSeconds")] = 0.0;
        measurement[QStringLiteral("drawCalls")] = stats.drawCalls;
        measurement[QStringLiteral("textureEstimateBytes")] = double(stats.textureBytes);
        measurement[QStringLiteral("sourceTextureBytes")] = double(stats.sourceTextureBytes);
        measurement[QStringLiteral("rounds")] = roundResults;
        QJsonArray measurementInvalid;
        if (totalDuration <= 0) measurementInvalid.append(QStringLiteral("non_positive_duration"));
        if (totalFrames < quint64(rounds) * 2) measurementInvalid.append(QStringLiteral("too_few_frame_submissions"));
        if (allCpu.empty()) measurementInvalid.append(QStringLiteral("empty_cpu_submission_samples"));
        if (allIntervals.empty()) measurementInvalid.append(QStringLiteral("empty_frame_interval_samples"));
        if (allTicks.empty()) measurementInvalid.append(QStringLiteral("empty_interaction_tick_samples"));
        if (totalSteps < quint64(rounds)) measurementInvalid.append(QStringLiteral("too_few_interaction_steps"));
        measurement[QStringLiteral("valid")] = measurementInvalid.isEmpty();
        measurement[QStringLiteral("invalidReasons")] = measurementInvalid;
        for (const auto &reason : measurementInvalid)
            invalidReasons.append(QStringLiteral("count %1: %2").arg(count).arg(reason.toString()));
        measurement[QStringLiteral("gpuTimeMs")] = QJsonValue::Null;
        measurement[QStringLiteral("gpuMemoryBytes")] = QJsonValue::Null;
        measurements.append(measurement);
    }

    const auto gpuName = queryGpuName();
    const auto &stats = canvas->statistics();
    QJsonObject report;
    report[QStringLiteral("schemaVersion")] = 2;
    report[QStringLiteral("kind")] = QStringLiteral("render3d-p0-benchmark");
    report[QStringLiteral("baselineSha")] = QString::fromUtf8(darkeyeBuildIdentity().commit);
    report[QStringLiteral("gitCommit")] = QString::fromUtf8(darkeyeBuildIdentity().commit);
    report[QStringLiteral("build")] = QJsonObject{
        {QStringLiteral("commit"), QString::fromUtf8(darkeyeBuildIdentity().commit)},
        {QStringLiteral("dirty"), darkeyeBuildIdentity().dirty},
        {QStringLiteral("patchSummary"), QString::fromUtf8(darkeyeBuildIdentity().patchSummary)},
        {QStringLiteral("source"), QStringLiteral("build-time git rev-parse HEAD + git status/diff")},
        {QStringLiteral("executableSourceRoot"), QString::fromUtf8(darkeyeBuildIdentity().source)}};
    report[QStringLiteral("qtVersion")] = QString::fromLatin1(qVersion());
    report[QStringLiteral("os")] = QSysInfo::prettyProductName();
    report[QStringLiteral("kernel")] = QSysInfo::kernelVersion();
    report[QStringLiteral("architecture")] = QSysInfo::currentCpuArchitecture();
    report[QStringLiteral("backend")] = stats.backend;
    report[QStringLiteral("deviceName")] = gpuName.isEmpty() ? QStringLiteral("unavailable") : gpuName;
    report[QStringLiteral("deviceId")] = QJsonValue::Null;
    report[QStringLiteral("vendorId")] = QJsonValue::Null;
    report[QStringLiteral("deviceType")] = QJsonValue::Null;
    report[QStringLiteral("deviceFieldsUnavailableReason")] = QStringLiteral(
        "The shared parent/candidate RenderStatistics API only exposes backend; deviceId/vendorId/deviceType are null in this acquisition fixture.");
    report[QStringLiteral("driverVersion")] = QJsonValue::Null;
    report[QStringLiteral("driverVersionUnavailableReason")] = QStringLiteral(
        "The fixed fixture does not expose a driver version through the shared public API.");
    report[QStringLiteral("pixelWidth")] = stats.pixelSize.width();
    report[QStringLiteral("pixelHeight")] = stats.pixelSize.height();
    report[QStringLiteral("logicalWidth")] = canvas->width();
    report[QStringLiteral("logicalHeight")] = canvas->height();
    report[QStringLiteral("requestedPhysicalWidth")] = width;
    report[QStringLiteral("requestedPhysicalHeight")] = height;
    report[QStringLiteral("dpr")] = canvas->devicePixelRatioF();
    report[QStringLiteral("samples")] = stats.samples;
    report[QStringLiteral("theme")] = theme;
    report[QStringLiteral("environment")] = QFileInfo(hdrPath).fileName();
    report[QStringLiteral("environmentPreset")] = QStringLiteral("legacy");
    report[QStringLiteral("motionLevel")] = QStringLiteral("full");
    report[QStringLiteral("shellPreset")] = QStringLiteral("original");
    report[QStringLiteral("lighting")] = lightingJson();
    report[QStringLiteral("scene")] = sceneMeta();
    report[QStringLiteral("covers")] = covers;
    report[QStringLiteral("benchmarkConfig")] = QJsonObject{
        {QStringLiteral("warmupMs"), warmupMs}, {QStringLiteral("roundMs"), roundMs},
        {QStringLiteral("rounds"), rounds}};
    report[QStringLiteral("measurements")] = measurements;
    report[QStringLiteral("gpuTimeMs")] = QJsonValue::Null;
    report[QStringLiteral("gpuMemoryBytes")] = QJsonValue::Null;
    report[QStringLiteral("gpuTimeUnavailableReason")] = QStringLiteral(
        "QRhi public API exposes no portable GPU timestamp query; use PIX/Xcode GPU capture.");
    report[QStringLiteral("gpuMemoryUnavailableReason")] = QStringLiteral(
        "Driver allocation totals are not exposed by QRhi; textureEstimateBytes is an estimate only.");
    report[QStringLiteral("gpuFeatureStatus")] = QJsonObject{
        {QStringLiteral("backendSource"), QStringLiteral("QRhi::backendName() via canvas statistics")},
        {QStringLiteral("deviceSource"), QStringLiteral("host platform GPU query; shared fixture API lacks driverInfo fields")},
        {QStringLiteral("timestampQuerySource"), QJsonValue::Null},
        {QStringLiteral("driverMemorySource"), QJsonValue::Null}};
    report[QStringLiteral("passed")] = invalidReasons.isEmpty();
    report[QStringLiteral("invalidReasons")] = QJsonArray::fromStringList(invalidReasons);
    report[QStringLiteral("note")] = QStringLiteral(
        "Acquisition-only fixed fixture sharing the same public DvdSceneWidget API at parent 16556280 and the candidate commit. "
        "Synthetic covers; production shelf lighting defaults (shadows=false, AO/IBL/HDR on, exposure 0.95); "
        "CPU submission/frame intervals only, not GPU time or presentation FPS.");
    if (!QDir().mkpath(QFileInfo(output).absolutePath())) return 2;
    QFile file(output);
    if (!file.open(QIODevice::WriteOnly)) return 2;
    file.write(QJsonDocument(report).toJson());
    file.close();
    return invalidReasons.isEmpty() ? 0 : 3;
}
