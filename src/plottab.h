#ifndef PLOTTAB_H
#define PLOTTAB_H

#include <QWidget>
#include <random>
#include <QSet>

#include "mysettings.h"
#include "mycustomplot.h"
#include "protocol.h"

namespace Ui
{
class PlotTab;
}

class QCheckBox;
class QMenu;

class PlotTab : public QWidget
{
    Q_OBJECT

public:
    explicit PlotTab(QWidget *parent = nullptr);
    ~PlotTab();

    void initQCP();
    void initSettings();
    void setReplotInterval(int msec);
    bool enabled();
    void setProtocolEngine(ProtocolEngine *engine);
public slots:
    void newData(const QByteArray &data);
    void setDecoder(QTextDecoder* decoder);
    void onThemeChanged(const QString& themeName);
    void onClearBehaviorChanged(bool clearBoth);
    void onClearSignalReceived();
    void onProtocolFrameDecoded(const DecodedFrame &frame);
    void refreshProtocolSources();
signals:
    void clearRxData();

private slots:
    void onQCPLegendDoubleClick(QCPLegend *legend, QCPAbstractLegendItem *item, QMouseEvent* event);
    void onQCPLegendClick(QCPLegend *legend, QCPAbstractLegendItem *item, QMouseEvent *event);
    void onQCPAxisDoubleClick(QCPAxis *axis);
    void onQCPMousePress(QMouseEvent *event);
    void onQCPMouseRelease(QMouseEvent *event);
    void onQCPMouseMoved(QMouseEvent *event);
    void onQCPSelectionChanged();
    void onXAxisChangedByUser(const QCPRange &newRange);
    void on_plot_tracerCheckBox_stateChanged(int arg1);
    void on_plot_fitXButton_clicked();
    void on_plot_fitYButton_clicked();
    void on_plot_dataNumBox_valueChanged(int arg1);
    void on_plot_clearButton_clicked();
    void on_plot_legendCheckBox_stateChanged(int arg1);
    void on_plot_XTypeBox_currentIndexChanged(int index);
    void savePlotPreference();
    void loadPreference();
    void processData();

private:
    Ui::PlotTab *ui;

    QString* plotBuf;
    qint64 plotCounter;
    QCPItemTracer* plotTracer;
    QCPItemText* plotText;
    int plotSelectedId = 0;
    QString plotSelectedName;
    QString plotFrameSeparator;
    QString plotDataSeparator;
    QString plotClearFlag;
    double plotXAxisWidth;
    QSharedPointer<QCPAxisTickerTime> plotTimeTicker = QSharedPointer<QCPAxisTickerTime>(new QCPAxisTickerTime);
    QSharedPointer<QCPAxisTicker> plotDefaultTicker;
    QTime plotTime;

    QMap<QCPAbstractLegendItem*, ulong> longPressCounter;

    QTextDecoder* decoder = nullptr;
    MySettings *settings;
    QRegularExpression* doubleRegex;

    QTimer* m_dataProcessTimer;
    std::default_random_engine* m_randEngine;
    QMap<QString, int> m_protoChannels;
    int m_protoCounter = 0;
    ProtocolEngine *m_protocolEngine = nullptr;
    QSet<QString> m_selectedSources;
    QHash<QString, QString> m_sourceLabels;
    QHash<QString, QCheckBox*> m_sourceChecks;
    bool m_updatingSourceUi = false;
    bool hasRawDataSource() const;
    QStringList selectedDataSources() const;
    void updateSourceButton();
    void setSourceChecked(const QString &source, bool checked, bool exclusive);
    int ensureProtoGraph(const QString &sourceKey, const QString &label);
    void notifyDataSourcesChanged();

    bool acceptClearSignal = false;

    void updateTracer(double x);
    QCPAbstractLegendItem *getLegendItemByPos(const QPointF &pos);
    void setGraphProperty(QCPAbstractLegendItem *item);
    inline double toDouble(const QString& str); // find valid value then convert
    void saveGraphProperty();
    void changeGraphNum(int newNum);
    void clearGraph();
};

#endif // PLOTTAB_H
