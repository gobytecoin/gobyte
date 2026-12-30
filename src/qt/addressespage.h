// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_ADDRESSESPAGE_H
#define BITCOIN_QT_ADDRESSESPAGE_H

#include <qt/addressbookpage.h>

#include <QWidget>

class AddressTableModel;

QT_BEGIN_NAMESPACE
class QPushButton;
class QStackedWidget;
QT_END_NAMESPACE

/** Page with the own addresses and the address book */
class AddressesPage : public QWidget
{
    Q_OBJECT

public:
    explicit AddressesPage(QWidget* parent = nullptr);

    void setModel(AddressTableModel* model);

public Q_SLOTS:
    void showTab(AddressBookPage::Tabs tab);

Q_SIGNALS:
    void requestReceivingAddress();

private:
    AddressBookPage* m_receiving;
    AddressBookPage* m_sending;
    QPushButton* m_button_receiving;
    QPushButton* m_button_sending;
    QStackedWidget* m_stack;
};

#endif // BITCOIN_QT_ADDRESSESPAGE_H
