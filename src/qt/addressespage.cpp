// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/addressespage.h>

#include <qt/guiutil.h>

#include <QButtonGroup>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

AddressesPage::AddressesPage(QWidget* parent) :
    QWidget(parent),
    m_receiving(new AddressBookPage(AddressBookPage::Embedded, AddressBookPage::ReceivingTab, this)),
    m_sending(new AddressBookPage(AddressBookPage::Embedded, AddressBookPage::SendingTab, this)),
    m_button_receiving(new QPushButton(tr("My addresses"), this)),
    m_button_sending(new QPushButton(tr("Address book"), this)),
    m_stack(new QStackedWidget(this))
{
    setObjectName("AddressesPage");

    QLabel* title = new QLabel(tr("Addresses"), this);
    title->setProperty("heading", "page");
    GUIUtil::setFont({title}, GUIUtil::FontWeight::Bold, 20);

    m_button_receiving->setObjectName("buttonReceivingAddresses");
    m_button_sending->setObjectName("buttonSendingAddresses");
    QButtonGroup* group = new QButtonGroup(this);
    for (QPushButton* button : {m_button_receiving, m_button_sending}) {
        button->setCheckable(true);
        button->setProperty("segment", true);
        group->addButton(button);
    }

    QHBoxLayout* title_layout = new QHBoxLayout();
    title_layout->addWidget(title);
    title_layout->addStretch();
    title_layout->addWidget(m_button_receiving);
    title_layout->addWidget(m_button_sending);

    // Embedded address books have no window of their own
    for (AddressBookPage* page : {m_receiving, m_sending}) {
        page->setWindowFlags(Qt::Widget);
        m_stack->addWidget(page);
    }
    QFrame* card = new QFrame(this);
    card->setProperty("card", true);
    QVBoxLayout* card_layout = new QVBoxLayout(card);
    card_layout->setContentsMargins(24, 16, 24, 16);
    card_layout->addWidget(m_stack);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 4, 16, 4);
    layout->setSpacing(12);
    layout->addLayout(title_layout);
    layout->addWidget(card);

    connect(m_button_receiving, &QPushButton::clicked, [this]() { showTab(AddressBookPage::ReceivingTab); });
    connect(m_button_sending, &QPushButton::clicked, [this]() { showTab(AddressBookPage::SendingTab); });
    connect(m_receiving, &AddressBookPage::requestReceivingAddress, this, &AddressesPage::requestReceivingAddress);
    showTab(AddressBookPage::ReceivingTab);

    GUIUtil::updateFonts();
}

void AddressesPage::setModel(AddressTableModel* model)
{
    m_receiving->setModel(model);
    m_sending->setModel(model);
}

void AddressesPage::showTab(AddressBookPage::Tabs tab)
{
    const bool receiving = tab == AddressBookPage::ReceivingTab;
    (receiving ? m_button_receiving : m_button_sending)->setChecked(true);
    m_stack->setCurrentWidget(receiving ? m_receiving : m_sending);
}
