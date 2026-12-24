#include "TransportBar.h"

#include "VtrKey.h"

#include <QHBoxLayout>

TransportBar::TransportBar(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(8, 0, 8, 2);
    row->setSpacing(22);
    auto* add = new VtrKey(tr("Add channel"), VtrKey::Glyph::Plus, VtrKey::Label::Above, this);
    record_ = new VtrKey(tr("Record all"), VtrKey::Glyph::Record, VtrKey::Label::Above, this);
    auto* stop = new VtrKey(tr("Stop all"), VtrKey::Glyph::Stop, VtrKey::Label::Above, this);
    // Equal widths keep RECORD ALL exactly in the middle of the window.
    int width = 0;
    for (VtrKey* k : {add, record_, stop}) width = std::max(width, k->sizeHint().width());
    row->addStretch(1);
    for (VtrKey* k : {add, record_, stop}) {
        k->setFixedWidth(width);
        row->addWidget(k);
    }
    row->addStretch(1);
    add->setToolTip(tr("Add channel (Ctrl+N)"));
    record_->setToolTip(tr("Record all channels (Ctrl+R)"));
    stop->setToolTip(tr("Stop all recordings (Ctrl+Shift+R)"));
    record_->setLamp(false);

    connect(add, &QAbstractButton::clicked, this, &TransportBar::addChannelClicked);
    connect(record_, &QAbstractButton::clicked, this, &TransportBar::recordAllClicked);
    connect(stop, &QAbstractButton::clicked, this, &TransportBar::stopAllClicked);
}

void TransportBar::setRecording(bool recording) { record_->setLamp(recording); }
