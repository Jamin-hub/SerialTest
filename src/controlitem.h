#ifndef CONTROLITEM_H
#define CONTROLITEM_H

#include <QWidget>
#include <QJsonObject>
#include <QMap>
#include <QVariant>
#include <QStringList>
#include <QVector>

class QCheckBox;
class QDoubleSpinBox;
class QLineEdit;
class QSlider;
class QTextCodec;
class QTimer;

namespace Ui
{
class ControlItem;
}

class ControlItem : public QWidget
{
    Q_OBJECT

public:
    enum Type
    {
        Command = 0,
        Slider,
        CheckBox,
        SpinBox,
    };

    explicit ControlItem(Type type = Command, QWidget *parent = nullptr);
    ~ControlItem();

    bool load(const QJsonObject& dict);
    QJsonObject save();

    // Protocol binding
    void setAvailableBindings(const QStringList& rules, const QMap<QString, QStringList>& fieldsByRule,
                              const QMap<QString, QString>& ruleDirections = QMap<QString, QString>());
    bool isBindingEnabled() const;
    QString bindRule() const;
    QString bindField() const;
    QStringList bindFields() const;
    QString bindDirection() const;
public slots:
    void setDataCodec(QTextCodec* codec);
    void applyRxFrame(const QVariantMap& values);
private slots:
    void on_minEdit_editingFinished();
    void on_maxEdit_editingFinished();
    void on_stepEdit_editingFinished();
    void on_confButton_clicked();
    void on_prefixBox_stateChanged(int arg1);
    void on_suffixBox_stateChanged(int arg1);
    void on_deleteButton_clicked();
    void on_prefixTypeBox_currentIndexChanged(int index);
    void on_suffixTypeBox_currentIndexChanged(int index);
    void on_autoBox_stateChanged(int arg1);
    void on_sendButton_clicked();
    void on_hexBox_stateChanged(int arg1);
    void on_protoButton_clicked();
    void on_spinPlusButton_clicked();
    void on_spinMinusButton_clicked();
private:
    struct SubControl
    {
        QString field;
        QWidget *container = nullptr;
        QLineEdit *commandEdit = nullptr;
        QSlider *slider = nullptr;
        QLineEdit *sliderEdit = nullptr;
        QCheckBox *checkBox = nullptr;
        QDoubleSpinBox *spinBox = nullptr;
    };

    Ui::ControlItem *ui;
    Type type;

    void initUI();
    void rebuildSubControls(const QStringList &fields, const QMap<QString, QVariant> &values, const QVariant &fallback);
    void clearSubControls();
    SubControl createSubControl(const QString &field, const QVariant &value, bool hasValue);
    QVariant valueOf(const SubControl &sub) const;
    QVariant saveValueOf(const SubControl &sub) const;
    void applyRangeToSubs();
    void updateBindingUi();
    void setRxText(const QString &fullText);
    QVariantMap currentFieldValues() const;
    QVariant currentSingleValue() const;
    QByteArray buildRawData() const;
    void applyBinding(const QString &rule, const QStringList &fields, const QString &dir,
                      bool enabled, const QVariant &fallback);
    int indexOfField(const QString &field) const;
    QString ruleDisplayFields() const;
    void sendIfAuto();

    QTextCodec* dataCodec = nullptr;
    QVector<SubControl> m_subs;
    bool m_bindEnabled = false;
    QString m_bindRule;
    QStringList m_bindFields;
    QString m_bindDir = QStringLiteral("both");
    QMap<QString, QVariant> m_pendingFieldValues;
    QVariant m_pendingContent;
    bool m_hasPendingContent = false;
    QMap<QString, QVariant> m_lastRxValues;
    QStringList m_ruleNames;
    QMap<QString, QStringList> m_fieldsByRule;
    QMap<QString, QString> m_ruleDirections;
    QTimer *m_sliderSendTimer = nullptr;
    bool m_applyingRx = false;
    bool m_bulkUpdating = false;
signals:
    void send(const QByteArray& data);
    void sendFrameRequest(const QString& rule, const QVariantMap& values);
};

#endif // CONTROLITEM_H
