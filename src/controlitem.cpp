#include "controlitem.h"
#include "ui_controlitem.h"
#include "util.h"
#include "multicombobox.h"

#include <QTextCodec>
#include <QTimer>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonValue>
#include <QLineEdit>
#include <QSlider>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QDialog>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QComboBox>
#include <QMessageBox>
#include <QFontMetrics>
#include <QSignalBlocker>

namespace
{
QString rxValueText(const QVariant &value)
{
    if(value.type() == QVariant::Bool)
        return value.toBool() ? QStringLiteral("1") : QStringLiteral("0");
    return value.toString();
}

QString directionText(const QString &dir)
{
    if(dir == QLatin1String("rx"))
        return QObject::tr("Rx");
    if(dir == QLatin1String("tx"))
        return QObject::tr("Tx");
    return QObject::tr("Both");
}

QString elidedFieldName(const QFont &font, const QString &field, int maxWidth)
{
    return QFontMetrics(font).elidedText(field, Qt::ElideRight, maxWidth);
}
} // namespace

ControlItem::ControlItem(Type type, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::ControlItem)
{
    ui->setupUi(this);
    this->type = type;

    m_sliderSendTimer = new QTimer(this);
    m_sliderSendTimer->setSingleShot(true);
    m_sliderSendTimer->setInterval(200);
    connect(m_sliderSendTimer, &QTimer::timeout, this, [this]()
    {
        if(ui->autoBox->isChecked() && !m_applyingRx && !m_bulkUpdating)
            on_sendButton_clicked();
    });

    ui->confGrp->hide();
    ui->bindValueLabel->hide();
    initUI();
    rebuildSubControls(QStringList(), QMap<QString, QVariant>(), QVariant());
    updateBindingUi();
}

ControlItem::~ControlItem()
{
    delete ui;
}

void ControlItem::initUI()
{
    ui->spinButtonsWidget->setVisible(type == SpinBox);
    ui->minEdit->setVisible(type == SpinBox || type == Slider);
    ui->maxEdit->setVisible(type == SpinBox || type == Slider);
    ui->stepEdit->setVisible(type == SpinBox || type == Slider);
    ui->autoBox->setVisible(type != Command);
    ui->autoLabel->setVisible(type != Command);
    ui->hexBox->setVisible(type == Command);
    ui->hexLabel->setVisible(type == Command);
    ui->prefixTypeBox->setVisible(ui->prefixBox->isChecked());
    ui->suffixTypeBox->setVisible(ui->suffixBox->isChecked());
    on_prefixTypeBox_currentIndexChanged(ui->prefixTypeBox->currentIndex());
    on_suffixTypeBox_currentIndexChanged(ui->suffixTypeBox->currentIndex());
    on_hexBox_stateChanged(ui->hexBox->checkState());
    on_autoBox_stateChanged(ui->autoBox->checkState());
    applyRangeToSubs();
    updateBindingUi();
}

void ControlItem::clearSubControls()
{
    QHBoxLayout *layout = qobject_cast<QHBoxLayout *>(ui->fieldHost->layout());
    if(layout)
    {
        while(QLayoutItem *item = layout->takeAt(0))
        {
            if(QWidget *w = item->widget())
                delete w;
            delete item;
        }
    }
    m_subs.clear();
}

int ControlItem::indexOfField(const QString &field) const
{
    for(int i = 0; i < m_subs.size(); ++i)
    {
        if(m_subs.at(i).field == field)
            return i;
    }
    return -1;
}

ControlItem::SubControl ControlItem::createSubControl(const QString &field, const QVariant &value, bool hasValue)
{
    SubControl sub;
    sub.field = field;
    QWidget *box = new QWidget(ui->fieldHost);
    box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    box->setMinimumHeight(34);
    sub.container = box;
    QHBoxLayout *lay = new QHBoxLayout(box);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(4);
    if(QHBoxLayout *host = qobject_cast<QHBoxLayout *>(ui->fieldHost->layout()))
        host->addWidget(box, 1);
    const QString tip = field.isEmpty() ? QString() : tr("Protocol field: %1").arg(field);

    if(type == Command)
    {
        QLineEdit *edit = new QLineEdit(box);
        edit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        edit->setMinimumWidth(96);
        const QString placeholder = field.isEmpty()
                ? (ui->hexBox->isChecked() ? tr("Command") + QStringLiteral("(Hex)") : tr("Command"))
                : field;
        edit->setPlaceholderText(placeholder);
        if(hasValue)
        {
            if(value.type() == QVariant::Bool)
                edit->setText(value.toBool() ? QStringLiteral("1") : QStringLiteral("0"));
            else
                edit->setText(value.toString());
        }
        if(!tip.isEmpty())
        {
            edit->setToolTip(tip);
            box->setToolTip(tip);
        }
        lay->addWidget(edit);
        connect(edit, &QLineEdit::returnPressed, this, [this]()
        {
            if(!m_applyingRx && !m_bulkUpdating)
                on_sendButton_clicked();
        });
        sub.commandEdit = edit;
    }
    else if(type == Slider)
    {
        if(!field.isEmpty())
        {
            QLabel *tag = new QLabel(box);
            tag->setText(elidedFieldName(tag->font(), field, 46));
            tag->setToolTip(tip);
            lay->addWidget(tag);
        }
        QSlider *slider = new QSlider(Qt::Horizontal, box);
        slider->setRange(0, 100);
        slider->setSingleStep(1);
        slider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        slider->setMinimumWidth(64);
        lay->addWidget(slider, 1);
        QLineEdit *edit = new QLineEdit(box);
        edit->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        edit->setFixedWidth(50);
        edit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        lay->addWidget(edit);
        int initial = 0;
        if(hasValue)
        {
            bool ok = false;
            const double d = value.toDouble(&ok);
            if(ok)
                initial = qRound(d);
        }
        initial = qBound(slider->minimum(), initial, slider->maximum());
        slider->setValue(initial);
        edit->setText(QString::number(initial));
        connect(slider, &QSlider::valueChanged, this, [edit](int v)
        {
            edit->setText(QString::number(v));
        });
        connect(slider, &QSlider::sliderReleased, this, [this]()
        {
            if(ui->autoBox->isChecked())
                sendIfAuto();
        });
        connect(slider, &QSlider::actionTriggered, this, [this](int action)
        {
            if((action == QSlider::SliderPageStepAdd || action == QSlider::SliderPageStepSub)
               && ui->autoBox->isChecked())
                m_sliderSendTimer->start();
        });
        connect(edit, &QLineEdit::editingFinished, this, [this, slider, edit]()
        {
            bool ok = false;
            int v = edit->text().toInt(&ok);
            if(!ok)
                v = slider->value();
            v = qBound(slider->minimum(), v, slider->maximum());
            edit->setText(QString::number(v));
            if(v == slider->value())
                return;
            slider->setValue(v);
            if(ui->autoBox->isChecked())
                sendIfAuto();
        });
        if(!tip.isEmpty())
        {
            slider->setToolTip(tip);
            edit->setToolTip(tip);
            box->setToolTip(tip);
        }
        sub.slider = slider;
        sub.sliderEdit = edit;
    }
    else if(type == SpinBox)
    {
        if(!field.isEmpty())
        {
            QLabel *tag = new QLabel(box);
            tag->setText(elidedFieldName(tag->font(), field, 46));
            tag->setToolTip(tip);
            lay->addWidget(tag);
        }
        QDoubleSpinBox *spin = new QDoubleSpinBox(box);
        spin->setDecimals(6);
        spin->setRange(0, 100);
        spin->setSingleStep(1);
        spin->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        spin->setMinimumWidth(88);
        lay->addWidget(spin, 1);
        double initial = 0;
        if(hasValue)
        {
            bool ok = false;
            const double d = value.toDouble(&ok);
            if(ok)
                initial = d;
        }
        initial = qBound(spin->minimum(), initial, spin->maximum());
        spin->setValue(initial);
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double)
        {
            if(ui->autoBox->isChecked())
                sendIfAuto();
        });
        if(!tip.isEmpty())
        {
            spin->setToolTip(tip);
            box->setToolTip(tip);
        }
        sub.spinBox = spin;
    }
    else
    {
        QCheckBox *check = new QCheckBox(box);
        check->setText(field);
        check->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        bool checked = false;
        if(hasValue)
        {
            if(value.type() == QVariant::Bool)
                checked = value.toBool();
            else
            {
                bool ok = false;
                const double d = value.toDouble(&ok);
                checked = ok && d != 0;
            }
        }
        check->setChecked(checked);
        box->setMinimumWidth(field.isEmpty() ? 44 : 88);
        connect(check, &QCheckBox::stateChanged, this, [this](int)
        {
            if(ui->autoBox->isChecked())
                sendIfAuto();
        });
        if(!tip.isEmpty())
        {
            check->setToolTip(tip);
            box->setToolTip(tip);
        }
        sub.checkBox = check;
    }
    m_subs.append(sub);
    return sub;
}

void ControlItem::rebuildSubControls(const QStringList &fields, const QMap<QString, QVariant> &values, const QVariant &fallback)
{
    clearSubControls();
    QHBoxLayout *layout = qobject_cast<QHBoxLayout *>(ui->fieldHost->layout());
    if(!layout)
        return;
    if(fields.isEmpty())
    {
        createSubControl(QString(), fallback, fallback.isValid());
    }
    else
    {
        for(const QString &field : fields)
        {
            const bool hasValue = values.contains(field);
            createSubControl(field, values.value(field), hasValue);
        }
    }
    applyRangeToSubs();
    ui->spinButtonsWidget->setVisible(type == SpinBox);
}

void ControlItem::applyRangeToSubs()
{
    if(m_subs.isEmpty())
        return;
    m_bulkUpdating = true;
    if(type == Slider)
    {
        int mn = ui->minEdit->text().toInt();
        int mx = ui->maxEdit->text().toInt();
        int step = ui->stepEdit->text().toInt();
        if(mx < mn)
            mx = mn;
        if(step < 1)
            step = 1;
        for(SubControl &sub : m_subs)
        {
            if(!sub.slider)
                continue;
            const int old = sub.slider->value();
            QSignalBlocker blocker(sub.slider);
            sub.slider->setRange(mn, mx);
            sub.slider->setSingleStep(step);
            sub.slider->setValue(qBound(mn, old, mx));
            if(sub.sliderEdit)
                sub.sliderEdit->setText(QString::number(sub.slider->value()));
        }
    }
    else if(type == SpinBox)
    {
        double mn = ui->minEdit->text().toDouble();
        double mx = ui->maxEdit->text().toDouble();
        double step = ui->stepEdit->text().toDouble();
        if(mx < mn)
            mx = mn;
        if(step <= 0)
            step = 1;
        for(SubControl &sub : m_subs)
        {
            if(!sub.spinBox)
                continue;
            const double old = sub.spinBox->value();
            QSignalBlocker blocker(sub.spinBox);
            sub.spinBox->setRange(mn, mx);
            sub.spinBox->setSingleStep(step);
            sub.spinBox->setValue(qBound(mn, old, mx));
        }
    }
    m_bulkUpdating = false;
}

void ControlItem::on_minEdit_editingFinished()
{
    applyRangeToSubs();
}

void ControlItem::on_maxEdit_editingFinished()
{
    applyRangeToSubs();
}

void ControlItem::on_stepEdit_editingFinished()
{
    applyRangeToSubs();
}

void ControlItem::on_confButton_clicked()
{
    if(ui->confButton->text() == QLatin1String(">"))
    {
        ui->confButton->setText(QStringLiteral("<"));
        ui->confGrp->setVisible(true);
        ui->mainGrp->setVisible(false);
    }
    else
    {
        ui->confButton->setText(QStringLiteral(">"));
        ui->confGrp->setVisible(false);
        ui->mainGrp->setVisible(true);
    }
}

void ControlItem::on_prefixBox_stateChanged(int arg1)
{
    Q_UNUSED(arg1)
    on_prefixTypeBox_currentIndexChanged(ui->prefixTypeBox->currentIndex());
}

void ControlItem::on_suffixBox_stateChanged(int arg1)
{
    Q_UNUSED(arg1)
    on_suffixTypeBox_currentIndexChanged(ui->suffixTypeBox->currentIndex());
}

void ControlItem::on_deleteButton_clicked()
{
    deleteLater();
}

void ControlItem::on_prefixTypeBox_currentIndexChanged(int index)
{
    ui->prefixTypeBox->setVisible(ui->prefixBox->isChecked());
    ui->prefixEdit->setVisible(index != 2 && index != 3 && ui->prefixBox->isChecked());
    ui->prefixEdit->setPlaceholderText(tr("Prefix") + ((index == 1) ? QStringLiteral("(Hex)") : QString()));
}

void ControlItem::on_suffixTypeBox_currentIndexChanged(int index)
{
    ui->suffixTypeBox->setVisible(ui->suffixBox->isChecked());
    ui->suffixEdit->setVisible(index != 2 && index != 3 && ui->suffixBox->isChecked());
    ui->suffixEdit->setPlaceholderText(tr("Suffix") + ((index == 1) ? QStringLiteral("(Hex)") : QString()));
}

void ControlItem::on_autoBox_stateChanged(int arg1)
{
    ui->sendButton->setVisible(arg1 != Qt::Checked);
    if(arg1 == Qt::Checked && ui->confGrp->isVisible())
    {
        // keep the advanced configuration visible; nothing else to do
    }
}

void ControlItem::on_hexBox_stateChanged(int arg1)
{
    const bool hex = (arg1 == Qt::Checked);
    for(const SubControl &sub : m_subs)
    {
        if(!sub.commandEdit)
            continue;
        if(sub.field.isEmpty())
            sub.commandEdit->setPlaceholderText(tr("Command") + (hex ? QStringLiteral("(Hex)") : QString()));
        else
            sub.commandEdit->setPlaceholderText(sub.field);
    }
}

void ControlItem::on_protoButton_clicked()
{
    if(m_ruleNames.isEmpty())
    {
        QMessageBox::information(this, tr("Protocol Settings"),
                                 tr("No protocol rules are loaded. Load or create a protocol first."));
        return;
    }
    QString initRule = m_bindRule;
    if(initRule.isEmpty() || !m_ruleNames.contains(initRule))
        initRule = m_ruleNames.first();
    QStringList initFields;
    const QStringList allFields = m_fieldsByRule.value(initRule);
    for(const QString &f : allFields)
    {
        if(m_bindFields.contains(f))
            initFields << f;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Protocol Settings"));
    dlg.setMinimumWidth(430);
    QVBoxLayout *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(16, 14, 16, 12);
    lay->setSpacing(10);

    QCheckBox *enableBox = new QCheckBox(tr("Bind Protocol"), &dlg);
    enableBox->setChecked(m_bindEnabled);
    lay->addWidget(enableBox);

    QFormLayout *form = new QFormLayout;
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    QComboBox *ruleBox = new QComboBox(&dlg);
    ruleBox->addItems(m_ruleNames);
    ruleBox->setCurrentText(initRule);
    ruleBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    ruleBox->setMinimumWidth(190);
    form->addRow(tr("Rule:"), ruleBox);

    MultiSelectComboBox *fieldBox = new MultiSelectComboBox(&dlg);
    fieldBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    fieldBox->setMinimumWidth(220);
    fieldBox->setItems(allFields, initFields);
    form->addRow(tr("Fields:"), fieldBox);

    QComboBox *dirBox = new QComboBox(&dlg);
    dirBox->addItem(tr("Both"), QStringLiteral("both"));
    dirBox->addItem(tr("Rx"), QStringLiteral("rx"));
    dirBox->addItem(tr("Tx"), QStringLiteral("tx"));
    dirBox->setMinimumWidth(110);
    int dirIdx = 0;
    if(m_bindDir == QLatin1String("rx")) dirIdx = 1;
    else if(m_bindDir == QLatin1String("tx")) dirIdx = 2;
    dirBox->setCurrentIndex(dirIdx);
    form->addRow(tr("Direction:"), dirBox);
    lay->addLayout(form);

    QLabel *hint = new QLabel(&dlg);
    hint->setWordWrap(true);
    lay->addWidget(hint);

    auto updateHint = [&]()
    {
        const QStringList selected = fieldBox->selectedItems();
        if(selected.isEmpty())
            hint->setText(tr("No fields selected. Select at least one field to create a data control."));
        else
            hint->setText(tr("%1 field(s) selected. Each selected field gets its own data control in this row; values are filled separately and sent together.")
                           .arg(selected.size()));
    };
    updateHint();

    auto updateEnabled = [&](bool on)
    {
        ruleBox->setEnabled(on);
        fieldBox->setEnabled(on);
        dirBox->setEnabled(on);
        hint->setEnabled(on || true);
    };
    updateEnabled(enableBox->isChecked());
    connect(enableBox, &QCheckBox::toggled, &dlg, updateEnabled);
    connect(fieldBox, &MultiSelectComboBox::selectionChanged, &dlg, updateHint);
    connect(ruleBox, &QComboBox::currentTextChanged, &dlg, [&](const QString &rule)
    {
        const QStringList newFields = m_fieldsByRule.value(rule);
        QStringList keep;
        for(const QString &f : fieldBox->selectedItems())
        {
            if(newFields.contains(f))
                keep << f;
        }
        fieldBox->setItems(newFields, keep);
        updateHint();
    });

    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, [&]()
    {
        if(enableBox->isChecked() && fieldBox->selectedItems().isEmpty())
        {
            QMessageBox::warning(&dlg, tr("Protocol Settings"), tr("Select at least one field."));
            return;
        }
        dlg.accept();
    });
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if(dlg.exec() != QDialog::Accepted)
        return;

    const bool enabled = enableBox->isChecked();
    const QString rule = ruleBox->currentText();
    const QStringList selected = fieldBox->selectedItems();
    QStringList ordered;
    for(const QString &f : m_fieldsByRule.value(rule))
    {
        if(selected.contains(f))
            ordered << f;
    }
    if(ordered.isEmpty())
        ordered = m_fieldsByRule.value(rule);
    const QVariant fallback = currentSingleValue();
    applyBinding(rule, ordered, dirBox->currentData().toString(), enabled, fallback);
}

void ControlItem::applyBinding(const QString &rule, const QStringList &fields, const QString &dir,
                               bool enabled, const QVariant &fallback)
{
    QMap<QString, QVariant> values = currentFieldValues();
    const bool wasEnabled = m_bindEnabled;
    m_bindEnabled = enabled;
    m_bindRule = rule;
    m_bindDir = dir.isEmpty() ? QStringLiteral("both") : dir;
    QStringList all = m_fieldsByRule.value(rule);
    QStringList ordered;
    for(const QString &f : all)
    {
        if(fields.contains(f))
            ordered << f;
    }
    if(ordered.isEmpty())
        ordered = all;
    m_bindFields = ordered;
    m_lastRxValues.clear();
    setRxText(QString());
    if(enabled && !ordered.isEmpty())
    {
        if(!wasEnabled && values.isEmpty() && fallback.isValid() && !ordered.isEmpty())
            values[ordered.first()] = fallback;
        rebuildSubControls(ordered, values, fallback);
    }
    else
    {
        QVariant single = fallback;
        if(single.type() == QVariant::Invalid && !values.isEmpty())
            single = values.first();
        rebuildSubControls(QStringList(), QMap<QString, QVariant>(), single);
    }
    updateBindingUi();
}

void ControlItem::on_spinPlusButton_clicked()
{
    m_bulkUpdating = true;
    for(SubControl &sub : m_subs)
    {
        if(sub.spinBox)
            sub.spinBox->stepUp();
    }
    m_bulkUpdating = false;
    if(ui->autoBox->isChecked())
        sendIfAuto();
}

void ControlItem::on_spinMinusButton_clicked()
{
    m_bulkUpdating = true;
    for(SubControl &sub : m_subs)
    {
        if(sub.spinBox)
            sub.spinBox->stepDown();
    }
    m_bulkUpdating = false;
    if(ui->autoBox->isChecked())
        sendIfAuto();
}

void ControlItem::sendIfAuto()
{
    if(!ui->autoBox->isChecked() || m_applyingRx || m_bulkUpdating)
        return;
    on_sendButton_clicked();
}

QVariant ControlItem::valueOf(const SubControl &sub) const
{
    if(type == Command)
    {
        if(!sub.commandEdit)
            return QVariant();
        const QString text = sub.commandEdit->text().trimmed();
        if(ui->hexBox->isChecked())
            return QVariant(QByteArray::fromHex(text.toLatin1()));
        if(ui->unescapeBox->isChecked())
        {
            QTextCodec *codec = dataCodec ? dataCodec : QTextCodec::codecForName("UTF-8");
            const QByteArray raw = Util::unescape(text, codec);
            const QString decoded = codec ? codec->toUnicode(raw) : QString::fromUtf8(raw);
            bool ok = false;
            const double d = decoded.trimmed().toDouble(&ok);
            if(ok && !decoded.trimmed().isEmpty())
                return QVariant(d);
            // Text that round-trips through the codec is passed as a string;
            // otherwise keep the exact unescaped bytes (for binary string fields).
            if(codec && codec->fromUnicode(decoded) == raw)
                return QVariant(decoded);
            return QVariant(raw);
        }
        bool ok = false;
        const double d = text.toDouble(&ok);
        if(ok && !text.isEmpty())
            return QVariant(d);
        return QVariant(text);
    }
    if(type == Slider)
        return QVariant(sub.slider ? sub.slider->value() : 0);
    if(type == CheckBox)
        return QVariant(sub.checkBox ? sub.checkBox->isChecked() : false);
    return QVariant(sub.spinBox ? sub.spinBox->value() : 0.0);
}

QVariant ControlItem::saveValueOf(const SubControl &sub) const
{
    if(type == Command)
        return sub.commandEdit ? sub.commandEdit->text() : QString();
    if(type == Slider)
        return sub.slider ? sub.slider->value() : 0;
    if(type == CheckBox)
        return sub.checkBox ? sub.checkBox->isChecked() : false;
    return sub.spinBox ? sub.spinBox->value() : 0.0;
}

QVariantMap ControlItem::currentFieldValues() const
{
    QVariantMap result;
    for(const SubControl &sub : m_subs)
    {
        if(!sub.field.isEmpty())
            result[sub.field] = saveValueOf(sub);
    }
    return result;
}

QVariant ControlItem::currentSingleValue() const
{
    if(m_subs.isEmpty())
        return QVariant();
    return saveValueOf(m_subs.first());
}

void ControlItem::applyRxFrame(const QVariantMap &values)
{
    if(!isBindingEnabled() || m_bindDir == QLatin1String("tx"))
        return;
    bool updated = false;
    for(const SubControl &sub : m_subs)
    {
        if(sub.field.isEmpty() || !values.contains(sub.field))
            continue;
        m_lastRxValues[sub.field] = values.value(sub.field);
        updated = true;
    }
    if(!updated)
        return;
    QStringList parts;
    const bool multiple = m_subs.size() > 1;
    for(const SubControl &sub : m_subs)
    {
        if(sub.field.isEmpty() || !m_lastRxValues.contains(sub.field))
            continue;
        const QString val = rxValueText(m_lastRxValues.value(sub.field));
        parts << (multiple ? sub.field + QLatin1Char('=') + val : val);
    }
    if(!parts.isEmpty())
        setRxText(tr("Rx: %1").arg(parts.join(QStringLiteral(", "))));
}

void ControlItem::setRxText(const QString &fullText)
{
    ui->bindValueLabel->setToolTip(fullText);
    if(fullText.isEmpty())
    {
        ui->bindValueLabel->clear();
        ui->bindValueLabel->hide();
        return;
    }
    QFontMetrics fm(ui->bindValueLabel->font());
    const int maxWidth = 260;
    const int textWidth = fm.horizontalAdvance(fullText);
    const int width = qMin(textWidth + 8, maxWidth);
    ui->bindValueLabel->setFixedWidth(width);
    if(textWidth > maxWidth - 4)
        ui->bindValueLabel->setText(fm.elidedText(fullText, Qt::ElideRight, maxWidth - 4));
    else
        ui->bindValueLabel->setText(fullText);
    ui->bindValueLabel->show();
}

QByteArray ControlItem::buildRawData() const
{
    QTextCodec *codec = dataCodec ? dataCodec : QTextCodec::codecForName("UTF-8");
    if(!codec)
        return QByteArray();
    QByteArray data;
    if(ui->prefixBox->isChecked())
    {
        if(ui->prefixTypeBox->currentIndex() == 0)
        {
            if(ui->unescapeBox->isChecked())
                data = Util::unescape(ui->prefixEdit->text(), codec);
            else
                data = codec->fromUnicode(ui->prefixEdit->text());
        }
        else if(ui->prefixTypeBox->currentIndex() == 1)
            data = QByteArray::fromHex(ui->prefixEdit->text().toLatin1());
        else if(ui->prefixTypeBox->currentIndex() == 2)
            data = "\r\n";
        else if(ui->prefixTypeBox->currentIndex() == 3)
            data = "\n";
    }

    const SubControl *sub = m_subs.isEmpty() ? nullptr : &m_subs.first();
    if(type == Command && sub && sub->commandEdit)
    {
        if(ui->hexBox->isChecked())
            data += QByteArray::fromHex(sub->commandEdit->text().toLatin1());
        else if(ui->unescapeBox->isChecked())
            data += Util::unescape(sub->commandEdit->text(), codec);
        else
            data += codec->fromUnicode(sub->commandEdit->text());
    }
    else if(type == Slider && sub && sub->slider)
        data += codec->fromUnicode(QString::number(sub->slider->value()));
    else if(type == CheckBox && sub && sub->checkBox)
        data += codec->fromUnicode(sub->checkBox->isChecked() ? "1" : "0");
    else if(type == SpinBox && sub && sub->spinBox)
        data += codec->fromUnicode(QString::number(sub->spinBox->value()));

    if(ui->suffixBox->isChecked())
    {
        if(ui->suffixTypeBox->currentIndex() == 0)
        {
            if(ui->unescapeBox->isChecked())
                data += Util::unescape(ui->suffixEdit->text(), codec);
            else
                data += codec->fromUnicode(ui->suffixEdit->text());
        }
        else if(ui->suffixTypeBox->currentIndex() == 1)
            data += QByteArray::fromHex(ui->suffixEdit->text().toLatin1());
        else if(ui->suffixTypeBox->currentIndex() == 2)
            data += "\r\n";
        else if(ui->suffixTypeBox->currentIndex() == 3)
            data += "\n";
    }
    return data;
}

void ControlItem::on_sendButton_clicked()
{
    if(m_applyingRx)
        return;
    if(isBindingEnabled())
    {
        if(m_bindDir == QLatin1String("rx"))
            return;
        if(m_bindRule.isEmpty() || m_bindFields.isEmpty())
            return;
        QVariantMap values;
        for(const SubControl &sub : m_subs)
        {
            if(sub.field.isEmpty())
                continue;
            values[sub.field] = valueOf(sub);
        }
        if(values.isEmpty())
            return;
        emit sendFrameRequest(m_bindRule, values);
        return;
    }
    emit send(buildRawData());
}

void ControlItem::setDataCodec(QTextCodec *codec)
{
    this->dataCodec = codec;
}

void ControlItem::setAvailableBindings(const QStringList &rules, const QMap<QString, QStringList> &fieldsByRule,
                                       const QMap<QString, QString> &ruleDirections)
{
    m_ruleNames = rules;
    m_fieldsByRule = fieldsByRule;
    m_ruleDirections = ruleDirections;

    QMap<QString, QVariant> values;
    QVariant fallback;
    if(m_subs.isEmpty())
    {
        if(m_hasPendingContent)
            fallback = m_pendingContent;
    }
    else
    {
        values = currentFieldValues();
        fallback = currentSingleValue();
    }
    for(auto it = m_pendingFieldValues.constBegin(); it != m_pendingFieldValues.constEnd(); ++it)
        values[it.key()] = it.value();
    if(m_hasPendingContent)
        fallback = m_pendingContent;

    QString rule = m_bindRule;
    if(rule.isEmpty() || !m_ruleNames.contains(rule))
        rule = m_ruleNames.isEmpty() ? QString() : m_ruleNames.first();
    const QStringList allFields = m_fieldsByRule.value(rule);
    QStringList chosen;
    for(const QString &f : allFields)
    {
        if(m_bindFields.contains(f))
            chosen << f;
    }
    if(chosen.isEmpty() && !allFields.isEmpty())
        chosen = allFields;
    const QString oldRule = m_bindRule;
    const QStringList oldFields = m_bindFields;
    m_bindRule = rule;
    m_bindFields = chosen;

    const bool bindingActive = m_bindEnabled && !chosen.isEmpty();
    if(bindingActive)
        rebuildSubControls(chosen, values, fallback);
    else
        rebuildSubControls(QStringList(), QMap<QString, QVariant>(), fallback);

    if(!m_ruleNames.isEmpty())
    {
        m_pendingFieldValues.clear();
        m_pendingContent = QVariant();
        m_hasPendingContent = false;
    }
    if(oldRule != m_bindRule || oldFields != m_bindFields)
    {
        m_lastRxValues.clear();
        setRxText(QString());
    }
    updateBindingUi();
}

void ControlItem::updateBindingUi()
{
    if(m_bindEnabled && !m_bindRule.isEmpty())
    {
        ui->protoButton->setToolTip(tr("Protocol: %1\nDirection: %2\nFields: %3")
                                    .arg(m_bindRule, directionText(m_bindDir), bindFields().join(QStringLiteral(", "))));
        ui->sendButton->setEnabled(m_bindDir != QLatin1String("rx"));
    }
    else
    {
        ui->protoButton->setToolTip(tr("Configure protocol fields for this control"));
        ui->sendButton->setEnabled(true);
    }
}

bool ControlItem::load(const QJsonObject &dict)
{
    type = static_cast<Type>(dict["type"].toInt());
    ui->nameEdit->setText(dict["name"].toString());
    ui->prefixBox->setChecked(dict["prefixEnabled"].toBool());
    ui->prefixTypeBox->setCurrentIndex(dict["prefixType"].toInt());
    ui->prefixEdit->setText(dict["prefix"].toString());
    ui->suffixBox->setChecked(dict["suffixEnabled"].toBool());
    ui->suffixTypeBox->setCurrentIndex(dict["suffixType"].toInt());
    ui->suffixEdit->setText(dict["suffix"].toString());
    ui->hexBox->setChecked(dict["hex"].toBool());
    ui->unescapeBox->setChecked(dict["unescape"].toBool());
    ui->autoBox->setChecked(dict["auto"].toBool());
    ui->minEdit->setText(dict.contains("min") ? dict["min"].toString() : QStringLiteral("0"));
    ui->maxEdit->setText(dict.contains("max") ? dict["max"].toString() : QStringLiteral("100"));
    ui->stepEdit->setText(dict.contains("step") ? dict["step"].toString() : QStringLiteral("1"));

    m_bindEnabled = dict["bindEnabled"].toBool(false);
    m_bindRule = dict["bindRule"].toString();
    m_bindDir = dict["bindDir"].toString("both").toLower();
    if(m_bindDir != QLatin1String("rx") && m_bindDir != QLatin1String("tx"))
        m_bindDir = QStringLiteral("both");
    m_bindFields.clear();
    if(dict.contains("bindFields") && dict["bindFields"].isArray())
    {
        for(const QJsonValue &v : dict["bindFields"].toArray())
        {
            const QString f = v.toString();
            if(!f.isEmpty() && !m_bindFields.contains(f))
                m_bindFields << f;
        }
    }
    if(m_bindFields.isEmpty() && !dict["bindField"].toString().isEmpty())
        m_bindFields << dict["bindField"].toString();

    m_pendingFieldValues.clear();
    if(dict.contains("fieldValues") && dict["fieldValues"].isObject())
    {
        const QJsonObject fv = dict["fieldValues"].toObject();
        for(auto it = fv.constBegin(); it != fv.constEnd(); ++it)
            m_pendingFieldValues[it.key()] = it.value().toVariant();
    }
    m_pendingContent = dict.contains("content") ? dict["content"].toVariant() : QVariant();
    m_hasPendingContent = dict.contains("content");
    if(m_pendingFieldValues.isEmpty() && m_hasPendingContent && !m_bindFields.isEmpty())
    {
        for(const QString &f : m_bindFields)
            m_pendingFieldValues[f] = m_pendingContent;
    }
    m_lastRxValues.clear();
    setRxText(QString());

    initUI();
    if(m_bindEnabled)
    {
        QStringList fields = m_bindFields;
        if(fields.isEmpty())
            fields = m_fieldsByRule.value(m_bindRule);
        if(fields.isEmpty())
            rebuildSubControls(QStringList(), QMap<QString, QVariant>(), m_pendingContent);
        else
            rebuildSubControls(fields, m_pendingFieldValues, m_pendingContent);
    }
    else
    {
        rebuildSubControls(QStringList(), QMap<QString, QVariant>(), m_pendingContent);
    }
    updateBindingUi();
    return true;
}

QJsonObject ControlItem::save()
{
    QJsonObject data;
    data["type"] = type;
    data["name"] = ui->nameEdit->text();
    data["prefixEnabled"] = ui->prefixBox->isChecked();
    data["prefixType"] = ui->prefixTypeBox->currentIndex();
    data["prefix"] = ui->prefixEdit->text();
    data["suffixEnabled"] = ui->suffixBox->isChecked();
    data["suffixType"] = ui->suffixTypeBox->currentIndex();
    data["suffix"] = ui->suffixEdit->text();
    data["hex"] = ui->hexBox->isChecked();
    data["unescape"] = ui->unescapeBox->isChecked();
    data["auto"] = ui->autoBox->isChecked();
    data["min"] = ui->minEdit->text();
    data["max"] = ui->maxEdit->text();
    data["step"] = ui->stepEdit->text();
    data["bindEnabled"] = m_bindEnabled;
    data["bindRule"] = m_bindRule;
    data["bindField"] = bindField();
    QJsonArray bindFieldsArray;
    for(const QString &f : m_bindFields)
        bindFieldsArray.append(f);
    data["bindFields"] = bindFieldsArray;
    data["bindDir"] = m_bindDir;
    if(!m_subs.isEmpty())
        data["content"] = QJsonValue::fromVariant(saveValueOf(m_subs.first()));
    QJsonObject fieldValues;
    for(const SubControl &sub : m_subs)
    {
        if(!sub.field.isEmpty())
            fieldValues[sub.field] = QJsonValue::fromVariant(saveValueOf(sub));
    }
    if(!fieldValues.isEmpty())
        data["fieldValues"] = fieldValues;
    return data;
}

bool ControlItem::isBindingEnabled() const
{
    return m_bindEnabled;
}

QString ControlItem::bindRule() const
{
    return m_bindRule;
}

QString ControlItem::bindField() const
{
    return m_bindFields.isEmpty() ? QString() : m_bindFields.first();
}

QStringList ControlItem::bindFields() const
{
    return m_bindFields;
}

QString ControlItem::bindDirection() const
{
    return m_bindDir;
}
