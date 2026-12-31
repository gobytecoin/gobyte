// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/masternodewidgets.h>

#include <interfaces/wallet.h>
#include <key_io.h>
#include <qt/bitcoinunits.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/walletmodel.h>
#include <support/allocators/secure.h>
#include <support/cleanse.h>
#include <utilstrencodings.h>

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

/** Clear a field with a secret key and overwrite its memory */
static void ClearSecret(QLineEdit* edit)
{
    // setText() also removes the history, clear() doesn't. After that, nothing else uses the old text, so it can be
    // overwritten.
    QString text = edit->text();
    edit->setText(QString());
    if (!text.isEmpty()) memory_cleanse(text.data(), text.size() * sizeof(QChar));
}

FeeSourcePicker::FeeSourcePicker(QWidget* parent) :
    QComboBox(parent)
{
    setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    setMinimumContentsLength(40);
    addItem(tr("Automatic (recommended)"));
}

void FeeSourcePicker::setWalletModel(WalletModel* wallet_model)
{
    while (count() > 1) {
        removeItem(count() - 1);
    }
    m_balances.clear();
    if (!wallet_model) return;

    m_balances = getBalances(wallet_model->wallet());
    std::vector<std::pair<CAmount, QString>> entries;
    for (const auto& entry : m_balances) {
        entries.emplace_back(entry.second, QString::fromStdString(EncodeDestination(entry.first)));
    }
    std::sort(entries.begin(), entries.end(), [](const std::pair<CAmount, QString>& a, const std::pair<CAmount, QString>& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });

    const int unit = wallet_model->getOptionsModel()->getDisplayUnit();
    for (const auto& entry : entries) {
        addItem(QString("%1 (%2)").arg(entry.second, BitcoinUnits::formatWithUnit(unit, entry.first, false, BitcoinUnits::separatorAlways)), entry.second);
    }
}

QString FeeSourcePicker::selectedAddress() const
{
    return currentData().toString();
}

std::map<CTxDestination, CAmount> FeeSourcePicker::getBalances(interfaces::Wallet& wallet)
{
    std::map<CTxDestination, CAmount> balances;
    for (const auto& group : wallet.listCoins()) {
        for (const auto& coin : group.second) {
            const COutPoint& outpoint = std::get<0>(coin);
            const interfaces::WalletTxOut& out = std::get<1>(coin);
            // Locked coins include the collaterals of masternodes
            if (out.is_spent || out.depth_in_main_chain < 0 || out.txout.nValue <= 0 || wallet.isLockedCoin(outpoint)) continue;
            CTxDestination dest;
            if (ExtractDestination(out.txout.scriptPubKey, dest)) balances[dest] += out.txout.nValue;
        }
    }
    return balances;
}

OperatorSecretWidget::OperatorSecretWidget(QWidget* parent) :
    QWidget(parent),
    m_edit(new QLineEdit(this))
{
    m_edit->setObjectName("operatorKey");
    m_edit->setEchoMode(QLineEdit::Password);
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_edit);
    setFocusProxy(m_edit);
    connect(m_edit, &QLineEdit::textChanged, this, &OperatorSecretWidget::changed);
}

OperatorSecretWidget::~OperatorSecretWidget()
{
    m_edit->disconnect(this);
    clear();
}

bool OperatorSecretWidget::parse(CBLSSecretKey& key) const
{
    SecureString hex;
    const QString text = m_edit->text();
    // Also accept the whole line of gobyte.conf
    for (int i = text.indexOf('=') + 1; i < text.size(); ++i) {
        if (!text.at(i).isSpace()) hex.push_back(text.at(i).toLatin1());
    }
    std::vector<unsigned char> bytes;
    if (hex.size() == BLS_CURVE_SECKEY_SIZE * 2 && std::all_of(hex.begin(), hex.end(), [](char c) { return HexDigit(c) >= 0; })) {
        bytes = ParseHex(hex.c_str());
    }
    key.SetByteVector(bytes);
    if (!bytes.empty()) memory_cleanse(bytes.data(), bytes.size());
    return key.IsValid();
}

bool OperatorSecretWidget::isValid() const
{
    CBLSSecretKey key;
    return parse(key);
}

bool OperatorSecretWidget::matches(const CBLSPublicKey& public_key) const
{
    CBLSSecretKey key;
    return parse(key) && public_key.IsValid() && key.GetPublicKey() == public_key;
}

bool OperatorSecretWidget::takeSecret(CBLSSecretKey& key)
{
    const bool valid = parse(key);
    clear();
    return valid;
}

void OperatorSecretWidget::clear()
{
    ClearSecret(m_edit);
}

/** How many characters of a new secret key have to be typed again */
static constexpr int CONFIRM_LENGTH{4};

OperatorKeyWidget::OperatorKeyWidget(const CBLSPublicKey& current, QWidget* parent) :
    QWidget(parent),
    m_current(current),
    m_radio_keep(new QRadioButton(tr("Keep the current key"), this)),
    m_radio_generate(new QRadioButton(tr("Create a new key"), this)),
    m_radio_existing(new QRadioButton(tr("Enter the public key that you got from an operator"), this)),
    m_generate_body(new QWidget(this)),
    m_secret_edit(new QLineEdit(m_generate_body)),
    m_confirm_edit(new QLineEdit(m_generate_body)),
    m_public_edit(new QLineEdit(this))
{
    m_radio_keep->setObjectName("radioKeepKey");
    m_radio_generate->setObjectName("radioCreateKey");
    m_radio_existing->setObjectName("radioEnterKey");
    m_secret_edit->setObjectName("newOperatorKey");
    m_secret_edit->setReadOnly(true);
    m_confirm_edit->setObjectName("confirmOperatorKey");
    m_confirm_edit->setMaxLength(CONFIRM_LENGTH);
    m_confirm_edit->setMaximumWidth(120);
    m_public_edit->setObjectName("operatorPublicKey");

    QPushButton* copy_button = new QPushButton(tr("Copy"), m_generate_body);
    copy_button->setObjectName("buttonCopyKey");
    copy_button->setProperty("secondary", true);
    copy_button->setAutoDefault(false);
    connect(copy_button, &QPushButton::clicked, this, [this] { GUIUtil::setClipboard(m_secret_edit->text()); });
    QHBoxLayout* secret_layout = new QHBoxLayout();
    secret_layout->addWidget(m_secret_edit);
    secret_layout->addWidget(copy_button);
    QLabel* save_label = new QLabel(tr("This is the secret key. Save this line now in the file %1 on the server. The wallet doesn't store it and shows it only here.").arg("gobyte.conf"), m_generate_body);
    save_label->setWordWrap(true);
    QLabel* confirm_label = new QLabel(tr("Type its last %1 characters to confirm that you saved it").arg(CONFIRM_LENGTH), m_generate_body);
    confirm_label->setWordWrap(true);

    QVBoxLayout* generate_layout = new QVBoxLayout(m_generate_body);
    generate_layout->setContentsMargins(24, 0, 0, 6);
    generate_layout->setSpacing(6);
    generate_layout->addWidget(save_label);
    generate_layout->addLayout(secret_layout);
    generate_layout->addWidget(confirm_label);
    generate_layout->addWidget(m_confirm_edit);
    QHBoxLayout* public_layout = new QHBoxLayout();
    public_layout->setContentsMargins(24, 0, 0, 0);
    public_layout->addWidget(m_public_edit);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(m_radio_keep);
    layout->addWidget(m_radio_generate);
    layout->addWidget(m_generate_body);
    layout->addWidget(m_radio_existing);
    layout->addLayout(public_layout);

    // In the order in which they are shown
    QWidget* previous = m_radio_keep;
    for (QWidget* next : std::initializer_list<QWidget*>{m_radio_generate, m_secret_edit, copy_button, m_confirm_edit, m_radio_existing, m_public_edit}) {
        setTabOrder(previous, next);
        previous = next;
    }

    m_radio_keep->setVisible(m_current.IsValid());
    (m_current.IsValid() ? m_radio_keep : m_radio_generate)->setChecked(true);
    for (QRadioButton* radio : {m_radio_keep, m_radio_generate, m_radio_existing}) {
        // On a Mac, the layout gives a radio button less space than it needs, and the last one would be cut off
        radio->setAttribute(Qt::WA_LayoutUsesWidgetRect);
        connect(radio, &QRadioButton::toggled, this, [this](bool checked) { if (checked) updateState(); });
    }
    connect(m_confirm_edit, &QLineEdit::textChanged, this, &OperatorKeyWidget::changed);
    connect(m_public_edit, &QLineEdit::textChanged, this, &OperatorKeyWidget::changed);
    updateState();
}

OperatorKeyWidget::~OperatorKeyWidget()
{
    ClearSecret(m_secret_edit);
}

void OperatorKeyWidget::updateState()
{
    if (m_radio_generate->isChecked() && !m_generated.IsValid()) {
        // Only one key for each dialog, so that a saved key stays valid if the user looks at the other choices
        CBLSSecretKey key;
        key.MakeNewKey();
        m_generated = key.GetPublicKey();
        std::vector<unsigned char> bytes = key.ToByteVector();
        std::string line = "masternodeblsprivkey=" + HexStr(bytes);
        m_secret_edit->setText(QString::fromStdString(line));
        m_secret_edit->setCursorPosition(0);
        memory_cleanse(bytes.data(), bytes.size());
        memory_cleanse(&line[0], line.size());
    }
    m_generate_body->setVisible(m_radio_generate->isChecked());
    m_public_edit->setVisible(m_radio_existing->isChecked());
    Q_EMIT changed();
}

CBLSPublicKey OperatorKeyWidget::publicKey() const
{
    if (m_radio_keep->isChecked()) return m_current;
    if (m_radio_generate->isChecked()) return m_generated;
    CBLSPublicKey key;
    key.SetHexStr(m_public_edit->text().trimmed().toStdString());
    return key;
}

bool OperatorKeyWidget::isValid() const
{
    if (m_radio_generate->isChecked()) {
        const QString typed = m_confirm_edit->text().trimmed();
        return typed.size() == CONFIRM_LENGTH && m_secret_edit->text().endsWith(typed, Qt::CaseInsensitive);
    }
    return publicKey().IsValid();
}
