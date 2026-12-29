#ifndef CONTROLITEM_H
#define CONTROLITEM_H

#include <QWidget>
#include <QJsonObject>
#include <QMap>
#include <QVariant>
#include <QStringList>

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
    void applyRxValue(const QVariant& value);
private slots:
    void on_slider_valueChanged(int value);

    void on_spinBoxUpButton_clicked();

    void on_spinBoxDownButton_clicked();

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

    void on_sliderEdit_editingFinished();

    void on_hexBox_stateChanged(int arg1);

    void on_slider_actionTriggered(int action);

    void onSliderReleased();
    void on_bindBox_stateChanged(int arg1);
    void on_bindRuleBox_currentTextChanged(const QString& text);
private:
    Ui::ControlItem *ui;
    Type type;

    void initUI();
    QVariant currentValue() const;
    QTextCodec* dataCodec;
    bool m_sliderPageChanged = false;
    qint64 m_lastSliderReleasedTimestamp = 0;
    QMap<QString, QStringList> m_fieldsByRule;
    QMap<QString, QString> m_ruleDirections;
    QString m_pendingBindRule;
    QStringList m_pendingBindFields;
    bool m_applyingRx = false;
signals:
    void send(const QByteArray& data);
    void sendFrameRequest(const QString& rule, const QVariantMap& values);
    void bindingChanged();

};

#endif // CONTROLITEM_H
