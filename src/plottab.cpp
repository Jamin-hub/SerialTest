#include "plottab.h"
#include "ui_plottab.h"

#include "legenditemdialog.h"
#include "miuixstyle.h"

#include <QCheckBox>
#include <QMenu>
#include <QWidgetAction>
#include <QToolButton>
#include <QElapsedTimer>
#include <algorithm>

PlotTab::PlotTab(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PlotTab)
{
    ui->setupUi(this);

    m_randEngine = new std::default_random_engine;
    doubleRegex = new QRegularExpression("-?\\d*\\.?\\d+"); // for +xxxxx and xxxxx. , just get xxxxx
    doubleRegex->optimize();
    // The advanced splitter/style row has been removed; these are the fixed defaults.
    plotFrameSeparator = "\n";
    plotDataSeparator = ",";
    plotClearFlag.clear();
}

PlotTab::~PlotTab()
{
    delete ui;
}

void PlotTab::initSettings()
{
    settings = MySettings::defaultSettings();
    loadPreference();

    connect(ui->plot_enaBox, &QCheckBox::clicked, this, &PlotTab::savePlotPreference);
    connect(ui->plot_latestBox, &QCheckBox::clicked, this, &PlotTab::savePlotPreference);
    connect(ui->plot_XTypeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PlotTab::savePlotPreference);
    // savePlotPreference() must be called after plot_dataNumBox is changed, so the signal is not connected there.
    connect(ui->plot_legendCheckBox, &QCheckBox::clicked, this, &PlotTab::savePlotPreference);
    connect(ui->plot_tracerCheckBox, &QCheckBox::clicked, this, &PlotTab::savePlotPreference);

}

void PlotTab::setReplotInterval(int msec)
{
    m_dataProcessTimer->setInterval(msec);
}

void PlotTab::initQCP()
{
    // init
    plotBuf = new QString();
    plotTracer = new QCPItemTracer(ui->qcpWidget);
    plotText = new QCPItemText(ui->qcpWidget);
    m_dataProcessTimer = new QTimer();
    plotDefaultTicker = ui->qcpWidget->xAxis->ticker();
    plotTime = QTime::currentTime();
    plotCounter = 0;
    plotXAxisWidth = ui->qcpWidget->xAxis->range().size();
    plotTimeTicker->setTimeFormat("%h:%m:%s.%z");
    plotTimeTicker->setTickCount(5);
    connect(m_dataProcessTimer, &QTimer::timeout, this, &PlotTab::processData);
    m_dataProcessTimer->setInterval(20);
    m_dataProcessTimer->start();


    // appearance
    ui->qcpWidget->axisRect()->setupFullAxesBox(true);
    ui->qcpWidget->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom | QCP::iSelectLegend | QCP::iSelectPlottables);
    ui->qcpWidget->legend->setSelectableParts(QCPLegend::spItems);
    plotTracer->setStyle(QCPItemTracer::tsCrosshair);
    plotTracer->setBrush(Qt::red);
    plotTracer->setInterpolating(false);
    plotTracer->setVisible(false);
    if(ui->qcpWidget->graphCount() > plotSelectedId)
        plotTracer->setGraph(ui->qcpWidget->graph(plotSelectedId));
    plotText->setPositionAlignment(Qt::AlignTop | Qt::AlignLeft);
    plotText->setTextAlignment(Qt::AlignLeft);
    plotText->position->setType(QCPItemPosition::ptAxisRectRatio);
    plotText->position->setCoords(0.01, 0.01);
    plotText->setPen(QPen(Qt::black));
    plotText->setPadding(QMargins(2, 2, 2, 2));
    plotText->setVisible(false);
    plotSelectedName = "";
    ui->qcpWidget->replot();

    // connect
    connect(ui->qcpWidget, &QCustomPlot::selectionChangedByUser, this, &PlotTab::onQCPSelectionChanged);
    connect(ui->qcpWidget->xAxis, QOverload<const QCPRange&>::of(&QCPAxis::rangeChanged), this, &PlotTab::onXAxisChangedByUser);
    connect(ui->qcpWidget, &QCustomPlot::legendDoubleClick, this, &PlotTab::onQCPLegendDoubleClick);
    connect(ui->qcpWidget, &QCustomPlot::legendClick, this, &PlotTab::onQCPLegendClick);
    connect(ui->qcpWidget, &QCustomPlot::axisDoubleClick, this, &PlotTab::onQCPAxisDoubleClick);
    connect(ui->qcpWidget, &QCustomPlot::mousePress, this, &PlotTab::onQCPMousePress);
    connect(ui->qcpWidget, &QCustomPlot::mouseRelease, this, &PlotTab::onQCPMouseRelease);
}

void PlotTab::onQCPLegendDoubleClick(QCPLegend *legend, QCPAbstractLegendItem *item, QMouseEvent* event)
{
    Q_UNUSED(legend)
    if((event->button() & Qt::LeftButton) == 0) // double click with left button
        return;
    if(item == nullptr)  // only react if item was clicked (user could have clicked on border padding of legend where there is no item, then item is 0)
        return;

    // hide/show a graph
    QCPPlottableLegendItem *plItem = qobject_cast<QCPPlottableLegendItem*>(item);
    QCPAbstractPlottable* pl = plItem->plottable();
    if(pl->visible())
    {
        pl->setName("*" + pl->name());
        pl->setVisible(false);
    }
    else
    {
        QString oldName = pl->name();
        if(oldName[0] == '*')
            pl->setName(oldName.right(oldName.size() - 1));
        pl->setVisible(true);
    }
    ui->qcpWidget->replot();
}

void PlotTab::onQCPLegendClick(QCPLegend *legend, QCPAbstractLegendItem *item, QMouseEvent* event)
{
    // Rename a graph by right clicking on its legend item(or long press on Android)
    Q_UNUSED(legend)
    if((event->button() & Qt::RightButton) == 0) // right click
        return;
    if(item == nullptr)
        return;
    setGraphProperty(item);
}

void PlotTab::onQCPAxisDoubleClick(QCPAxis *axis)
{
    if(axis == ui->qcpWidget->xAxis)
        on_plot_fitXButton_clicked();
    else if(axis == ui->qcpWidget->yAxis)
        on_plot_fitYButton_clicked();
}

void PlotTab::onQCPMousePress(QMouseEvent *event)
{
    QCPAbstractLegendItem* item = getLegendItemByPos(event->pos());
    if(item == nullptr)
        return;
    longPressCounter[item] = event->timestamp();
}

void PlotTab::onQCPMouseRelease(QMouseEvent *event)
{
    QCPAbstractLegendItem* item = getLegendItemByPos(event->pos());
    if(item == nullptr)
        return;
    ulong pressTimestamp = longPressCounter[item]; // default value is 0
    ulong releaseTimestamp = event->timestamp();
    // timeout=700 is used in QTapAndHoldGesture, so this threshold should be fine
    if(pressTimestamp != 0 && releaseTimestamp > pressTimestamp && releaseTimestamp - pressTimestamp > 700)
    {
        qDebug() << "long pressed!";
        setGraphProperty(item);
    }
    longPressCounter[item] = 0; // avoid multi click
}

void PlotTab::onQCPMouseMoved(QMouseEvent *event)
{
    if(ui->plot_tracerCheckBox->isChecked())
    {
        double x = ui->qcpWidget->xAxis->pixelToCoord(event->pos().x());
        updateTracer(x);
    }
}

void PlotTab::on_plot_dataNumBox_valueChanged(int arg1)
{
    changeGraphNum(arg1);
    longPressCounter.clear();
    savePlotPreference();
}

void PlotTab::changeGraphNum(int newNum)
{
    if(ui->plot_XTypeBox->currentIndex() == 1) // use first data as X
        newNum--;
    int delta = newNum - ui->qcpWidget->graphCount();
    QCPGraph* currGraph;
    if(delta > 0)
    {
        std::uniform_int_distribution<int> dist(10, 235);
        auto rng = std::bind(dist, std::ref(*m_randEngine));
        const QVector<QColor> palette = MiuixStyle::accentSeries();
        for(int i = 0; i < delta; i++)
        {
            currGraph = ui->qcpWidget->addGraph();
            currGraph->setPen(palette.isEmpty() ? QColor(rng(), rng(), rng())
                                                : palette.at(ui->qcpWidget->graphCount() % palette.size()));
            currGraph->setSelectable(QCP::stWhole);
        }
    }
    else if(delta < 0)
    {
        delta = -delta;
        for(int i = 0; i < delta; i++)
            ui->qcpWidget->removeGraph(ui->qcpWidget->graphCount() - 1);
        // Only drop the protocol channel mappings that pointed at removed
        // graphs; keeping the remaining ones avoids recreating (and re-raising
        // Data Num for) channels that are still on screen.
        const int remaining = ui->qcpWidget->graphCount();
        for(auto it = m_protoChannels.begin(); it != m_protoChannels.end(); )
        {
            if(it.value() >= remaining)
                it = m_protoChannels.erase(it);
            else
                ++it;
        }
    }
}

void PlotTab::on_plot_clearButton_clicked()
{
    clearGraph();
    emit clearRxData();
}

void PlotTab::clearGraph()
{
    int num;
    plotCounter = 0;
    plotTime = QTime::currentTime();
    num = ui->qcpWidget->graphCount();
    for(int i = 0; i < num; i++)
        ui->qcpWidget->graph(i)->data()->clear(); // use data()->clear() rather than data().clear()
    plotBuf->clear();
    m_protoCounter = 0;
    ui->qcpWidget->replot();
}

void PlotTab::on_plot_legendCheckBox_stateChanged(int arg1)
{
    ui->qcpWidget->legend->setVisible(arg1 == Qt::Checked);
    ui->qcpWidget->replot();
}

void PlotTab::updateTracer(double x)
{
    plotTracer->setGraphKey(x);
    plotTracer->updatePosition();

    double xValue = plotTracer->position->key();
    double yValue = plotTracer->position->value();
    plotText->setText((plotSelectedName + "\n%2, %3").arg(xValue).arg(yValue));
    ui->qcpWidget->replot();
}

void PlotTab::on_plot_tracerCheckBox_stateChanged(int arg1)
{
    if(arg1 == Qt::Checked)
    {
        connect(ui->qcpWidget, &QCustomPlot::mouseMove, this, &PlotTab::onQCPMouseMoved);
        plotTracer->setVisible(true);
        plotText->setVisible(true);
    }
    else
    {
        disconnect(ui->qcpWidget, &QCustomPlot::mouseMove, this, &PlotTab::onQCPMouseMoved);
        plotTracer->setVisible(false);
        plotText->setVisible(false);
    }
    ui->qcpWidget->replot();
}

void PlotTab::on_plot_fitXButton_clicked()
{
    ui->qcpWidget->xAxis->rescale(true);
    ui->qcpWidget->replot();
}

void PlotTab::on_plot_fitYButton_clicked()
{
    ui->qcpWidget->yAxis->rescale(true);
    ui->qcpWidget->replot();
}

void PlotTab::onQCPSelectionChanged()
{
    // Copied from official interaction demo
    // A legendItem and a plottable cannot be both selected by user.
    // synchronize selection of graphs with selection of corresponding legend items:
    QCPGraph *graph;
    for(int i = 0; i < ui->qcpWidget->graphCount(); ++i)
    {
        graph = ui->qcpWidget->graph(i);
        QCPPlottableLegendItem *item = ui->qcpWidget->legend->itemWithPlottable(graph);
        if(item->selected() || graph->selected())
        {
            plotSelectedId = i;
            item->setSelected(true);
            graph->setSelection(QCPDataSelection(graph->data()->dataRange()));
        }
    }
    graph = ui->qcpWidget->graph(plotSelectedId);
    plotTracer->setGraph(graph);
    plotSelectedName = ui->qcpWidget->legend->itemWithPlottable(graph)->plottable()->name();
}

void PlotTab::on_plot_XTypeBox_currentIndexChanged(int index)
{
    if(index == 1 && ui->plot_dataNumBox->value() == 1) // use first data as X axis
    {
        ui->plot_dataNumBox->setValue(2);
        ui->plot_dataNumBox->setMinimum(2);
        // no need to call on_plot_dataNumBox_valueChanged();
    }
    else
    {
        ui->plot_dataNumBox->setMinimum(1);
    }
    if(index == 2)
    {
        ui->qcpWidget->xAxis->setTicker(plotTimeTicker);
    }
    else
    {
        ui->qcpWidget->xAxis->setTicker(plotDefaultTicker);
    }
}


void PlotTab::onXAxisChangedByUser(const QCPRange &newRange)
{
    plotXAxisWidth = newRange.size();
}

void PlotTab::saveGraphProperty()
{
    if(settings->group() != "")
        return;
    QStringList nameList, colorList;
    settings->beginGroup("SerialTest_Plot");

    // don't use ui->plot_dataNumBox->value() there, the actural num of graphs might be value() or value()-1
    for(int i = 0; i < ui->qcpWidget->graphCount(); i++)
    {
        QCPAbstractPlottable* g = ui->qcpWidget->graph(i);
        QString gName = g->name();
        if(!g->visible() && gName[0] == '*')
            nameList << gName.right(gName.size() - 1);
        else
            nameList << gName;
        colorList << g->pen().color().name();
    }
    settings->setValue("GraphName", nameList);
    settings->setValue("GraphColor", colorList);
    settings->endGroup();
}

void PlotTab::savePlotPreference()
{
    if(settings->group() != "")
        return;
    settings->beginGroup("SerialTest_Plot");
    settings->setValue("Enabled", ui->plot_enaBox->isChecked());
    settings->setValue("Latest", ui->plot_latestBox->isChecked());
    settings->setValue("XType", ui->plot_XTypeBox->currentIndex());
    settings->setValue("DataNum", ui->plot_dataNumBox->value());
    settings->setValue("Legend", ui->plot_legendCheckBox->isChecked());
    settings->setValue("Tracer", ui->plot_tracerCheckBox->isChecked());
    QStringList sources = selectedDataSources();
    sources.sort();
    settings->setValue("DataSources", sources);
    settings->setValue("DataSource", sources.contains("raw") || sources.isEmpty() ? QStringLiteral("raw") : sources.first());
    settings->endGroup();
}

void PlotTab::loadPreference()
{
    QStringList nameList, colorList;
    int nameNum, colorNum;

    settings->beginGroup("SerialTest_Plot");
    ui->plot_enaBox->setChecked(settings->value("Enabled", false).toBool());
    ui->plot_latestBox->setChecked(settings->value("Latest", false).toBool());
    ui->plot_XTypeBox->setCurrentIndex(settings->value("XType", 0).toInt());
    ui->plot_dataNumBox->setValue(settings->value("DataNum", 1).toInt());
    ui->plot_legendCheckBox->setChecked(settings->value("Legend", false).toBool());
    ui->plot_tracerCheckBox->setChecked(settings->value("Tracer", false).toBool());
    colorList = settings->value("GraphColor", QStringList()).toStringList();
    nameList = settings->value("GraphName", QStringList()).toStringList();
    QStringList savedSources = settings->value("DataSources", QStringList()).toStringList();
    if(savedSources.isEmpty())
    {
        const QString legacy = settings->value("DataSource", "raw").toString();
        if(!legacy.isEmpty())
            savedSources.append(legacy);
    }
    settings->endGroup();
    {
        if(savedSources.isEmpty())
            savedSources.append("raw");
        m_selectedSources.clear();
        for(const QString &src : savedSources)
        {
            if(m_sourceLabels.contains(src))
                m_selectedSources.insert(src);
        }
        if(m_selectedSources.isEmpty())
            m_selectedSources.insert("raw");
        if(m_selectedSources.contains("raw"))
        {
            m_selectedSources.clear();
            m_selectedSources.insert("raw");
        }
        m_updatingSourceUi = true;
        for(auto it = m_sourceChecks.constBegin(); it != m_sourceChecks.constEnd(); ++it)
        {
            if(it.value())
                it.value()->setChecked(m_selectedSources.contains(it.key()));
        }
        m_updatingSourceUi = false;
        updateSourceButton();
    }
    settings->beginGroup("SerialTest");
    settings->endGroup();
    changeGraphNum(ui->plot_dataNumBox->value());
    // don't use ui->plot_dataNumBox->value() there, the actural num of graphs might be value() or value()-1
    nameNum = ui->qcpWidget->graphCount();
    colorNum = nameNum < colorList.size() ? nameNum : colorList.size();
    nameNum = nameNum < nameList.size() ? nameNum : nameList.size();
    for(int i = 0; i < colorNum; i++)
        ui->qcpWidget->graph(i)->setPen(QColor(colorList[i]));
    for(int i = 0; i < nameNum; i++)
        ui->qcpWidget->graph(i)->setName(nameList[i]);

}

bool PlotTab::enabled()
{
    return ui->plot_enaBox->isChecked();
}

void PlotTab::newData(const QByteArray& data)
{
    plotBuf->append(decoder->toUnicode(data));
}

void PlotTab::processData()
{
    if(!hasRawDataSource())
    {
        // Protocol data source mode: curves are fed by onProtocolFrameDecoded().
        plotBuf->clear();
        return;
    }
    double currKey = 0;
    bool hasData = false;
    int i;
    QStringList dataList;
    if(plotBuf->isEmpty())
        return;

    // Parse in bounded slices and remove consumed text once. The old loop
    // called processEvents() and plotBuf->remove(0, ...) for every line,
    // which became quadratic and froze the UI on large bursts.
    int consumed = 0;
    int processed = 0;
    const int maxFramesPerTick = 2000;
    QElapsedTimer sliceTimer;
    sliceTimer.start();
    while(processed < maxFramesPerTick && sliceTimer.elapsed() < 15)
    {
        i = plotBuf->indexOf(plotFrameSeparator, consumed);
        if(i < 0)
            break;
        hasData = true;
        dataList = plotBuf->mid(consumed, i - consumed).split(plotDataSeparator);
        consumed = i + plotFrameSeparator.length();
        ++processed;
        plotCounter++;
        if(!plotClearFlag.isEmpty() && dataList[0] == plotClearFlag)
        {
            clearGraph();
        }
        else if(ui->plot_XTypeBox->currentIndex() == 0)
        {
            currKey = plotCounter;
            for(i = 0; i < ui->plot_dataNumBox->value() && i < dataList.length(); i++)
                ui->qcpWidget->graph(i)->addData(currKey, toDouble(dataList[i]));
        }
        else if(ui->plot_XTypeBox->currentIndex() == 1)
        {
            currKey = toDouble(dataList[0]);
            for(i = 1; i < ui->plot_dataNumBox->value() && i < dataList.length(); i++)
                ui->qcpWidget->graph(i - 1)->addData(currKey, toDouble(dataList[i]));
        }
        else if(ui->plot_XTypeBox->currentIndex() == 2)
        {
            currKey = plotTime.msecsTo(QTime::currentTime()) / 1000.0;
            for(i = 0; i < ui->plot_dataNumBox->value() && i < dataList.length(); i++)
                ui->qcpWidget->graph(i)->addData(currKey, toDouble(dataList[i]));
        }
    }
    if(consumed > 0)
        plotBuf->remove(0, consumed);
    if(!hasData)
    {
        if(plotBuf->size() > 1024 * 1024 * 256) // 256MB threshold
        {
            qDebug() << "plotBuf full!";
            plotBuf->clear();
        }
        return;
    }
    else if(ui->plot_latestBox->isChecked())
    {
        ui->qcpWidget->xAxis->blockSignals(true);
        ui->qcpWidget->xAxis->setRange(currKey, plotXAxisWidth, Qt::AlignRight);
        ui->qcpWidget->xAxis->blockSignals(false);
        if(ui->plot_tracerCheckBox->isChecked())
            updateTracer(currKey);
    }
    ui->qcpWidget->replot(QCustomPlot::rpQueuedReplot);
}

void PlotTab::setProtocolEngine(ProtocolEngine *engine)
{
    if(m_protocolEngine == engine)
        return;
    if(m_protocolEngine)
        disconnect(m_protocolEngine, &ProtocolEngine::configChanged, this, &PlotTab::refreshProtocolSources);
    m_protocolEngine = engine;
    if(m_protocolEngine)
        connect(m_protocolEngine, &ProtocolEngine::configChanged, this, &PlotTab::refreshProtocolSources);
    refreshProtocolSources();
}

bool PlotTab::hasRawDataSource() const
{
    return m_selectedSources.isEmpty() || m_selectedSources.contains("raw");
}

QStringList PlotTab::selectedDataSources() const
{
    return m_selectedSources.values();
}

void PlotTab::updateSourceButton()
{
    if(!ui || !ui->plot_dataSourceButton)
        return;
    QStringList labels;
    for(const QString &src : m_selectedSources)
        labels.append(m_sourceLabels.value(src, src));
    QString text;
    if(hasRawDataSource() || labels.isEmpty())
        text = tr("Raw Data");
    else if(labels.size() == 1)
        text = labels.first();
    else
        text = tr("%1 selected").arg(labels.size());
    ui->plot_dataSourceButton->setText(text);
    ui->plot_dataSourceButton->setToolTip(labels.join("\n"));
}

void PlotTab::refreshProtocolSources()
{
    if(!ui || !ui->plot_dataSourceButton)
        return;
    if(m_selectedSources.isEmpty())
        m_selectedSources.insert("raw");

    QHash<QString, QString> labels;
    labels.insert("raw", tr("Raw Data"));
    if(m_protocolEngine)
    {
        const QVector<ProtocolRule> rules = m_protocolEngine->rules();
        for(const ProtocolRule &rule : rules)
        {
            for(const ProtocolField &f : rule.fields)
            {
                QString label = rule.name + " · " + f.name;
                if(!f.unit.isEmpty())
                    label += " (" + f.unit + ")";
                labels.insert("proto:" + rule.name + ":" + f.name, label);
            }
        }
    }
    // Drop selections whose protocol field no longer exists.
    QSet<QString> kept;
    for(const QString &src : m_selectedSources)
    {
        if(labels.contains(src))
            kept.insert(src);
    }
    if(kept.isEmpty())
        kept.insert("raw");
    if(kept.contains("raw"))
    {
        kept.clear();
        kept.insert("raw");
    }
    m_selectedSources = kept;
    m_sourceLabels = labels;

    QMenu *menu = new QMenu(ui->plot_dataSourceButton);
    m_sourceChecks.clear();
    auto addItem = [&](const QString &key, const QString &label)
    {
        QWidgetAction *wa = new QWidgetAction(menu);
        QCheckBox *cb = new QCheckBox(label, menu);
        cb->setChecked(m_selectedSources.contains(key));
        connect(cb, &QCheckBox::toggled, this, [this, key](bool checked)
        {
            if(m_updatingSourceUi)
                return;
            setSourceChecked(key, checked, key == "raw");
            notifyDataSourcesChanged();
        });
        wa->setDefaultWidget(cb);
        menu->addAction(wa);
        m_sourceChecks.insert(key, cb);
    };
    addItem("raw", tr("Raw Data"));
    for(auto it = labels.constBegin(); it != labels.constEnd(); ++it)
    {
        if(it.key() == "raw")
            continue;
        // Insert in protocol definition order rather than QHash order below.
    }
    if(m_protocolEngine)
    {
        const QVector<ProtocolRule> rules = m_protocolEngine->rules();
        for(const ProtocolRule &rule : rules)
        {
            for(const ProtocolField &f : rule.fields)
            {
                const QString key = "proto:" + rule.name + ":" + f.name;
                addItem(key, labels.value(key));
            }
        }
    }
    ui->plot_dataSourceButton->setMenu(menu);
    updateSourceButton();
}

void PlotTab::setSourceChecked(const QString &source, bool checked, bool exclusive)
{
    m_updatingSourceUi = true;
    if(source == "raw")
    {
        if(checked)
        {
            m_selectedSources.clear();
            m_selectedSources.insert("raw");
        }
        else
        {
            m_selectedSources.remove("raw");
            if(m_selectedSources.isEmpty())
                m_selectedSources.insert("raw");
        }
    }
    else
    {
        if(checked)
        {
            m_selectedSources.remove("raw");
            m_selectedSources.insert(source);
        }
        else
        {
            m_selectedSources.remove(source);
            if(m_selectedSources.isEmpty())
                m_selectedSources.insert("raw");
        }
    }
    Q_UNUSED(exclusive)
    for(auto it = m_sourceChecks.constBegin(); it != m_sourceChecks.constEnd(); ++it)
    {
        if(it.value())
            it.value()->setChecked(m_selectedSources.contains(it.key()));
    }
    m_updatingSourceUi = false;
    updateSourceButton();
}

void PlotTab::notifyDataSourcesChanged()
{
    clearGraph();
    if(!hasRawDataSource())
    {
        // When selecting protocol channels, make sure Data Num is large enough
        // to show all of them. This happens only when the selection changes,
        // so a manual reduction afterwards is respected.
        int protoCount = 0;
        for(const QString &src : m_selectedSources)
        {
            if(src.startsWith("proto:"))
                ++protoCount;
        }
        if(protoCount > ui->plot_dataNumBox->value())
        {
            ui->plot_dataNumBox->blockSignals(true);
            ui->plot_dataNumBox->setValue(protoCount);
            ui->plot_dataNumBox->blockSignals(false);
        }
    }
    for(const QString &src : m_selectedSources)
    {
        if(src.startsWith("proto:"))
            ensureProtoGraph(src, m_sourceLabels.value(src, src));
    }
    updateSourceButton();
    savePlotPreference();
}

int PlotTab::ensureProtoGraph(const QString &sourceKey, const QString &label)
{
    if(m_protoChannels.contains(sourceKey))
    {
        const int existing = m_protoChannels.value(sourceKey);
        if(existing >= 0 && existing < ui->qcpWidget->graphCount())
        {
            ui->qcpWidget->graph(existing)->setName(label);
            return existing;
        }
    }
    int graphIndex = -1;
    const QList<int> used = m_protoChannels.values();
    for(int i = 0; i < ui->qcpWidget->graphCount(); ++i)
    {
        if(used.contains(i))
            continue;
        QCPGraph *g = ui->qcpWidget->graph(i);
        if(g && g->dataCount() == 0 && (g->name().isEmpty() || g->name().startsWith("Graph ")))
        {
            graphIndex = i;
            break;
        }
    }
    if(graphIndex < 0)
    {
        // Data Num is the curve budget. Never allocate beyond it and never
        // overwrite the spin box here: doing so made incoming protocol frames
        // keep bumping the value, so the user could only increase it.
        if(ui->qcpWidget->graphCount() >= ui->plot_dataNumBox->value())
            return -1;
        graphIndex = ui->qcpWidget->graphCount();
        ui->qcpWidget->addGraph();
    }
    QCPGraph *graph = ui->qcpWidget->graph(graphIndex);
    if(graph)
    {
        graph->setSelectable(QCP::stWhole);
        const QVector<QColor> palette = MiuixStyle::accentSeries();
        const QColor curveColor = palette.isEmpty()
            ? QColor::fromHsv((m_protoChannels.size() * 67 + 200) % 360, 210, 235)
            : palette.at(m_protoChannels.size() % palette.size());
        graph->setPen(curveColor);
        graph->setName(label);
    }
    m_protoChannels.insert(sourceKey, graphIndex);
    return graphIndex;
}

void PlotTab::onProtocolFrameDecoded(const DecodedFrame &frame)
{
    if(!enabled() || !frame.ok)
        return;
    if(hasRawDataSource() || m_selectedSources.isEmpty())
        return;
    QStringList keys = frame.fieldOrder;
    if(keys.isEmpty())
        keys = frame.fields.keys();
    int plotted = 0;
    for(const QString &key : keys)
    {
        if(key.endsWith("_unit"))
            continue;
        const QString sourceKey = "proto:" + frame.ruleName + ":" + key;
        if(!m_selectedSources.contains(sourceKey))
            continue;
        const QVariant v = frame.fields.value(key);
        if(!v.isValid())
            continue;
        bool ok = false;
        const double value = v.toDouble(&ok);
        if(!ok)
            continue;
        const QString label = m_sourceLabels.value(sourceKey, frame.ruleName + " · " + key);
        const int graphIndex = ensureProtoGraph(sourceKey, label);
        if(graphIndex >= 0 && graphIndex < ui->qcpWidget->graphCount())
        {
            ui->qcpWidget->graph(graphIndex)->addData(m_protoCounter, value);
            ++plotted;
        }
    }
    if(plotted == 0)
        return;
    ++m_protoCounter;
    if(ui->plot_latestBox->isChecked())
    {
        ui->qcpWidget->xAxis->blockSignals(true);
        ui->qcpWidget->xAxis->setRange(m_protoCounter, plotXAxisWidth, Qt::AlignRight);
        ui->qcpWidget->xAxis->blockSignals(false);
        if(ui->plot_tracerCheckBox->isChecked())
            updateTracer(m_protoCounter);
    }
    ui->qcpWidget->replot(QCustomPlot::rpQueuedReplot);
}

void PlotTab::setDecoder(QTextDecoder *decoder)
{
    if(this->decoder != nullptr)
        delete this->decoder;
    this->decoder = decoder;
}

void PlotTab::onThemeChanged(const QString &themeName)
{
    const QStringList darkThemeList = {"qdss_dark", "miuix_dark"};
    bool isDarkTheme = darkThemeList.contains(themeName);
    ui->qcpWidget->setDarkStyle(isDarkTheme);
}

void PlotTab::onClearBehaviorChanged(bool clearBoth)
{
    acceptClearSignal = clearBoth;
}

void PlotTab::onClearSignalReceived()
{
    if(acceptClearSignal)
    {
        clearGraph();
    }
}

QCPAbstractLegendItem* PlotTab::getLegendItemByPos(const QPointF &pos)
{
    int i;
    if(!ui->qcpWidget->legend->visible()) // a bug in QCustomPlot v2.10, visibility needs to be checked
        return nullptr;
    if(ui->qcpWidget->legend->selectTest(pos, false) == -1.0)
        return nullptr;
    for(i = 0; i < ui->qcpWidget->legend->itemCount(); i++)
    {
        QCPAbstractLegendItem* it = ui->qcpWidget->legend->item(i);
        if(it->selectTest(pos, false) != -1.0)
        {
            return it;
        }
    }
    return nullptr;
}

void PlotTab::setGraphProperty(QCPAbstractLegendItem *item)
{
    QCPPlottableLegendItem *plItem = qobject_cast<QCPPlottableLegendItem*>(item);
    QCPAbstractPlottable* pl = plItem->plottable();
    QString oldName = pl->name();
    oldName = (!pl->visible() && oldName[0] == '*') ? oldName.right(oldName.size() - 1) : oldName;
    LegendItemDialog dialog(oldName, pl->pen().color());
    if(dialog.exec() == QDialog::Accepted)
    {
        pl->setName((pl->visible() ? "" : "*") + dialog.getName());
        pl->setPen(dialog.getColor());
        ui->qcpWidget->replot();
        saveGraphProperty();
    }
}

inline double PlotTab::toDouble(const QString& str)
{
    return doubleRegex->match(str).captured().toDouble();
}
