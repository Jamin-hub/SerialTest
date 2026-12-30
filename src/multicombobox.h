#ifndef MULTISELECTCOMBOBOX_H
#define MULTISELECTCOMBOBOX_H

#include <QComboBox>
#include <QStringList>

class QStandardItemModel;

// A combo box whose popup stays open while items are checked/unchecked,
// allowing multiple selections (e.g. binding a control to several fields).
class MultiSelectComboBox : public QComboBox
{
    Q_OBJECT
public:
    explicit MultiSelectComboBox(QWidget *parent = nullptr);

    // Replaces the item list and selects the given entries; all items are
    // selected when the selection is empty (protocol binding default).
    void setItems(const QStringList &items, const QStringList &selected = QStringList());
    QStringList items() const;
    QStringList selectedItems() const;
    void setSelectedItems(const QStringList &selected);

    // Kept for compatibility with QComboBox usage.
    QString currentText() const;

    void showPopup() override;
    void hidePopup() override;

signals:
    void selectionChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateDisplayText();

    QStandardItemModel *m_model = nullptr;
    bool m_updating = false;
    bool m_ignoreHide = false;
};

#endif // MULTISELECTCOMBOBOX_H
