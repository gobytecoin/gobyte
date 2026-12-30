// Copyright (c) 2011-2015 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/forms/ui_receiverequestdialog.h>
#include <qt/receiverequestdialog.h>

#include <qt/bitcoinunits.h>
#include <qt/guiconstants.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>

#include <QClipboard>
#include <QDrag>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>

#if defined(HAVE_CONFIG_H)
#include <config/gobyte-config.h> /* for USE_QRCODE */
#endif

#ifdef USE_QRCODE
#include <qrencode.h>
#endif

QRImageWidget::QRImageWidget(QWidget* parent) :
    QLabel(parent), contextMenu(0)
{
    contextMenu = new QMenu(this);
    QAction* saveImageAction = new QAction(tr("&Save Image..."), this);
    connect(saveImageAction, SIGNAL(triggered()), this, SLOT(saveImage()));
    contextMenu->addAction(saveImageAction);
    QAction* copyImageAction = new QAction(tr("&Copy Image"), this);
    connect(copyImageAction, SIGNAL(triggered()), this, SLOT(copyImage()));
    contextMenu->addAction(copyImageAction);
}

bool QRImageWidget::setRequest(const QString& uri, const QString& address, int size)
{
    clear();
#ifdef USE_QRCODE
    if (uri.isEmpty()) return false;

    // limit URI length
    if (uri.length() > MAX_URI_LENGTH) {
        setText(tr("Resulting URI too long, try to reduce the text for label / message."));
        return false;
    }
    QRcode* code = QRcode_encodeString(uri.toUtf8().constData(), 0, QR_ECLEVEL_L, QR_MODE_8, 1);
    if (!code) {
        setText(tr("Error encoding URI into QR Code."));
        return false;
    }
    const QColor background = GUIUtil::getThemedQColor(GUIUtil::ThemedColor::QR_BACKGROUND);
    const QColor foreground = GUIUtil::getThemedQColor(GUIUtil::ThemedColor::QR_PIXEL);
    QImage qrImage = QImage(code->width + 6, code->width + 6, QImage::Format_RGB32);
    qrImage.fill(background);
    unsigned char* p = code->data;
    for (int y = 0; y < code->width; y++) {
        for (int x = 0; x < code->width; x++) {
            qrImage.setPixel(x + 3, y + 3, (*p & 1) ? foreground.rgb() : background.rgb());
            p++;
        }
    }
    QRcode_free(code);
    // Create the image with respect to the device pixel ratio
    const int height = size + 20;
    const qreal scale = qApp->devicePixelRatio();
    QImage qrAddrImage = QImage(size * scale, height * scale, QImage::Format_RGB32);
    qrAddrImage.setDevicePixelRatio(scale);
    QPainter painter(&qrAddrImage);
    // Fill the whole image with border color
    qrAddrImage.fill(GUIUtil::getThemedQColor(GUIUtil::ThemedColor::BORDER_WIDGET));
    // Create a 2px/2px smaller rect and fill it with background color to keep the 1px border with the border color
    QRect paddedRect = QRect(1, 1, size - 2, height - 2);
    painter.fillRect(paddedRect, background);
    painter.drawImage(2, 2, qrImage.scaled(size - 4, size - 4));
    // calculate ideal font size
    QFont font = GUIUtil::getFontNormal();
    font.setPointSizeF(GUIUtil::calculateIdealFontSize(paddedRect.width() - 20, address, font));
    // paint the address
    painter.setFont(font);
    painter.setPen(foreground);
    paddedRect.setHeight(size + 3);
    painter.drawText(paddedRect, Qt::AlignBottom | Qt::AlignCenter, address);
    painter.end();

    setPixmap(QPixmap::fromImage(qrAddrImage));
    return true;
#else
    return false;
#endif
}

QImage QRImageWidget::exportImage()
{
    if (!pixmap())
        return QImage();
    return pixmap()->toImage();
}

void QRImageWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && pixmap()) {
        event->accept();
        QMimeData* mimeData = new QMimeData;
        mimeData->setImageData(exportImage());

        QDrag* drag = new QDrag(this);
        drag->setMimeData(mimeData);
        drag->exec();
    } else {
        QLabel::mousePressEvent(event);
    }
}

void QRImageWidget::saveImage()
{
    if (!pixmap())
        return;
    QString fn = GUIUtil::getSaveFileName(this, tr("Save QR Code"), QString(), tr("PNG Image (*.png)"), nullptr);
    if (!fn.isEmpty()) {
        exportImage().save(fn);
    }
}

void QRImageWidget::copyImage()
{
    if (!pixmap())
        return;
    QApplication::clipboard()->setImage(exportImage());
}

void QRImageWidget::contextMenuEvent(QContextMenuEvent* event)
{
    if (!pixmap())
        return;
    contextMenu->exec(event->globalPos());
}

ReceiveRequestDialog::ReceiveRequestDialog(QWidget* parent) :
    QDialog(parent),
    ui(new Ui::ReceiveRequestDialog),
    model(0)
{
    ui->setupUi(this);

    GUIUtil::updateFonts();

#ifndef USE_QRCODE
    ui->btnSaveAs->setVisible(false);
    ui->lblQRCode->setVisible(false);
#endif

    connect(ui->btnSaveAs, SIGNAL(clicked()), ui->lblQRCode, SLOT(saveImage()));
}

ReceiveRequestDialog::~ReceiveRequestDialog()
{
    delete ui;
}

void ReceiveRequestDialog::setModel(WalletModel* _model)
{
    this->model = _model;

    if (_model)
        connect(_model->getOptionsModel(), SIGNAL(displayUnitChanged(int)), this, SLOT(update()));

    // update the display unit if necessary
    update();
}

void ReceiveRequestDialog::setInfo(const SendCoinsRecipient& _info)
{
    this->info = _info;
    update();
}

void ReceiveRequestDialog::update()
{
    if (!model)
        return;
    QString target = info.label;
    if (target.isEmpty())
        target = info.address;
    setWindowTitle(tr("Request payment to %1").arg(target));

    QString uri = GUIUtil::formatBitcoinURI(info);
    QString html;
    html += "<html>";
    html += "<b>" + tr("Payment information") + "</b><br><br>";
    html += "<b>" + tr("URI") + "</b>: ";
    html += QString("<a style=\"%1\"href=\"").arg(GUIUtil::getThemedStyleQString(GUIUtil::ThemedStyle::TS_COMMAND)) +
            uri + "\">" + GUIUtil::HtmlEscape(uri) + "</a><br>";
    html += "<b>" + tr("Address") + "</b>: " + GUIUtil::HtmlEscape(info.address) + "<br>";
    if (info.amount)
        html += "<b>" + tr("Amount") + "</b>: " + BitcoinUnits::formatHtmlWithUnit(model->getOptionsModel()->getDisplayUnit(), info.amount) + "<br>";
    if (!info.label.isEmpty())
        html += "<b>" + tr("Label") + "</b>: " + GUIUtil::HtmlEscape(info.label) + "<br>";
    if (!info.message.isEmpty())
        html += "<b>" + tr("Message") + "</b>: " + GUIUtil::HtmlEscape(info.message) + "<br>";
    if (model->isMultiwallet()) {
        html += "<b>" + tr("Wallet") + "</b>: " + GUIUtil::HtmlEscape(model->getWalletName()) + "<br>";
    }
    ui->outUri->setText(html);

#ifdef USE_QRCODE
    ui->btnSaveAs->setEnabled(ui->lblQRCode->setRequest(uri, info.address));
#endif
}

void ReceiveRequestDialog::on_btnCopyURI_clicked()
{
    GUIUtil::setClipboard(GUIUtil::formatBitcoinURI(info));
}

void ReceiveRequestDialog::on_btnCopyAddress_clicked()
{
    GUIUtil::setClipboard(info.address);
}
