#include "PreviewWidget.h"

#include "Theme.h"

#include <QImage>
#include <QMatrix3x3>
#include <QOpenGLContext>
#include <QPainter>
#include <QPainterPath>

namespace {

const char* kVertexShader = R"(
attribute vec2 aPos;
attribute vec2 aUv;
varying vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

const char* kFragmentShader = R"(
#ifdef GL_ES
precision mediump float;
#endif
varying vec2 vUv;
uniform sampler2D texY;
uniform sampler2D texU;
uniform sampler2D texV;
uniform mat3 yuvToRgb;
void main() {
    vec3 yuv = vec3(texture2D(texY, vUv).r - 0.0627451,
                    texture2D(texU, vUv).r - 0.5019608,
                    texture2D(texV, vUv).r - 0.5019608);
    gl_FragColor = vec4(clamp(yuvToRgb * yuv, 0.0, 1.0), 1.0);
}
)";

// Limited-range YCbCr -> full-range RGB (rows: R, G, B; columns: Y, Cb, Cr).
const float kBt709[9] = {1.16438f, 0.0f, 1.79274f, 1.16438f, -0.21325f, -0.53291f, 1.16438f, 2.11240f, 0.0f};
const float kBt601[9] = {1.16438f, 0.0f, 1.59603f, 1.16438f, -0.39176f, -0.81297f, 1.16438f, 2.01723f, 0.0f};

} // namespace

PreviewWidget::PreviewWidget(QWidget* parent) : QOpenGLWidget(parent) {
    setMinimumSize(16, 9);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

PreviewWidget::~PreviewWidget() {
    makeCurrent();
    releaseGL();
    doneCurrent();
}

void PreviewWidget::releaseGL() {
    if (glReady_ && textures_[0]) glDeleteTextures(3, textures_);
    textures_[0] = textures_[1] = textures_[2] = 0;
    glReady_ = false;
}

void PreviewWidget::setImage(const opticmos::PreviewImagePtr& image) {
    const uint64_t oldSeq = image_ ? image_->sequence : 0;
    const uint64_t newSeq = image ? image->sequence : 0;
    if (image == image_ && oldSeq == newSeq) return;
    image_ = image;
    update();
}

void PreviewWidget::setOverlay(const Overlay& overlay) {
    if (overlay == overlay_) return;
    overlay_ = overlay;
    update();
}

void PreviewWidget::initializeGL() {
    initializeOpenGLFunctions();
    const QSurfaceFormat fmt = context()->format();
    useRedFormat_ = !context()->isOpenGLES() && fmt.majorVersion() >= 3;

    if (!program_.addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader) ||
        !program_.addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader)) {
        qWarning("Preview shader compilation failed: %s", qPrintable(program_.log()));
        return;
    }
    program_.bindAttributeLocation("aPos", 0);
    program_.bindAttributeLocation("aUv", 1);
    if (!program_.link()) {
        qWarning("Preview shader link failed: %s", qPrintable(program_.log()));
        return;
    }

    glGenTextures(3, textures_);
    for (GLuint t : textures_) {
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    texW_ = texH_ = 0;
    uploadedSeq_ = 0;
    glReady_ = true;

    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, [this] {
        makeCurrent();
        releaseGL();
        doneCurrent();
    });
}

void PreviewWidget::uploadPlanes() {
    const opticmos::PreviewImage& img = *image_;
    const GLenum format = useRedFormat_ ? 0x1903 /* GL_RED */ : GL_LUMINANCE;
    const GLint internal = useRedFormat_ ? 0x8229 /* GL_R8 */ : GL_LUMINANCE;
    const bool resize = img.width != texW_ || img.height != texH_;
    const uint8_t* planes[3] = {img.y.data(), img.u.data(), img.v.data()};
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int i = 0; i < 3; ++i) {
        const int w = i == 0 ? img.width : img.width / 2;
        const int h = i == 0 ? img.height : img.height / 2;
        glBindTexture(GL_TEXTURE_2D, textures_[i]);
        if (resize) glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, GL_UNSIGNED_BYTE, planes[i]);
        else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, format, GL_UNSIGNED_BYTE, planes[i]);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);  // Qt's glyph cache assumes the default
    texW_ = img.width;
    texH_ = img.height;
    uploadedSeq_ = img.sequence;
}

QRect PreviewWidget::imageRect() const {
    const int w = width();
    const int h = height();
    const double aspect = image_ && image_->height > 0 ? static_cast<double>(image_->width) / image_->height : 16.0 / 9.0;
    int iw = w;
    int ih = static_cast<int>(w / aspect);
    if (ih > h) {
        ih = h;
        iw = static_cast<int>(h * aspect);
    }
    return QRect((w - iw) / 2, (h - ih) / 2, iw, ih);
}

void PreviewWidget::paintGL() {
    // Raw GL goes between begin/endNativePainting so QPainter's own GL state
    // (used for the overlay text below) is saved and restored around it.
    QPainter p(this);
    p.beginNativePainting();
    const QColor bg = theme::kPreviewBg;
    glClearColor(bg.redF(), bg.greenF(), bg.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (image_ && glReady_) {
        if (image_->sequence != uploadedSeq_ || texW_ == 0) uploadPlanes();

        const qreal dpr = devicePixelRatioF();
        const QRect r = imageRect();
        glViewport(static_cast<GLint>(r.x() * dpr), static_cast<GLint>((height() - r.bottom() - 1) * dpr),
                   static_cast<GLsizei>(r.width() * dpr), static_cast<GLsizei>(r.height() * dpr));

        static const GLfloat verts[] = {-1, -1, 0, 1, 1, -1, 1, 1, -1, 1, 0, 0, 1, 1, 1, 0};
        program_.bind();
        for (int i = 0; i < 3; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, textures_[i]);
        }
        program_.setUniformValue("texY", 0);
        program_.setUniformValue("texU", 1);
        program_.setUniformValue("texV", 2);
        const bool sd = image_->colorSpace == AVCOL_SPC_SMPTE170M || image_->colorSpace == AVCOL_SPC_BT470BG;
        program_.setUniformValue("yuvToRgb", QMatrix3x3(sd ? kBt601 : kBt709));

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), verts);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), verts + 2);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);

        for (int i = 2; i >= 0; --i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        program_.release();
    }
    p.endNativePainting();

    if (image_ && !glReady_) {
        // No usable OpenGL (e.g. some remote sessions): show luma only.
        QImage luma(image_->y.data(), image_->width, image_->height, image_->width, QImage::Format_Grayscale8);
        p.drawImage(imageRect(), luma);
    }
    paintOverlay(p);
}

void PreviewWidget::paintOverlay(QPainter& p) {
    p.setRenderHint(QPainter::Antialiasing);
    const QRect r = imageRect();
    const bool small = r.width() < 260;  // thumbnail: the corner labels would collide

    if (!overlay_.message.isEmpty()) {
        p.fillRect(r, QColor(0, 0, 0, image_ ? 150 : 0));
        QFont f = font();
        f.setPixelSize(std::min(std::max(14, r.height() / 9), std::max(7, r.width() / 12)));
        f.setBold(true);
        f.setLetterSpacing(QFont::PercentageSpacing, 108);
        p.setFont(f);
        p.setPen(overlay_.messageColor.isValid() ? overlay_.messageColor : theme::kMuted);
        const QString detail = small ? QString() : overlay_.detail;
        QRect textRect = r;
        if (!detail.isEmpty()) textRect.setBottom(r.center().y() + f.pixelSize() / 2);
        p.drawText(textRect, detail.isEmpty() ? Qt::AlignCenter : (Qt::AlignHCenter | Qt::AlignBottom), overlay_.message);
        if (!detail.isEmpty()) {
            QFont d = font();
            d.setPixelSize(std::max(10, r.height() / 22));
            p.setFont(d);
            p.setPen(theme::kMuted);
            QRect detailRect(r.left() + 12, r.center().y() + f.pixelSize() / 2 + 6, r.width() - 24, r.height() / 3);
            p.drawText(detailRect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, detail);
        }
    }

    const int pad = small ? 3 : std::max(6, r.height() / 36);
    QFont labelFont = font();
    labelFont.setPixelSize(std::clamp(r.height() / 26, 10, 16));
    labelFont.setBold(true);
    p.setFont(labelFont);
    const QFontMetrics fm(labelFont);

    if (overlay_.recording) {
        const QString text = QStringLiteral("REC");
        const int h = fm.height() + 4;
        const int dot = h / 2;
        QRect badge(r.left() + pad, r.top() + pad, fm.horizontalAdvance(text) + dot + 18, h);
        QPainterPath path;
        path.addRoundedRect(badge, 3, 3);
        p.fillPath(path, theme::kRecord);
        p.setBrush(Qt::white);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QRect(badge.left() + 6, badge.center().y() - dot / 2 + 1, dot, dot));
        p.setPen(Qt::white);
        p.drawText(badge.adjusted(dot + 10, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
    }

    if (small) return;

    auto label = [&](const QString& text, Qt::Alignment align) {
        if (text.isEmpty()) return;
        const QFontMetrics lfm = p.fontMetrics();
        QRect box(0, 0, lfm.horizontalAdvance(text) + 12, lfm.height() + 4);
        if (align & Qt::AlignLeft) box.moveBottomLeft(QPoint(r.left() + pad, r.bottom() - pad));
        else box.moveBottomRight(QPoint(r.right() - pad, r.bottom() - pad));
        QPainterPath path;
        path.addRoundedRect(box, 3, 3);
        p.fillPath(path, QColor(0, 0, 0, 150));
        p.setPen(theme::kText);
        p.drawText(box, Qt::AlignCenter, text);
    };
    QFont mono(theme::monoFontFamily());
    mono.setPixelSize(labelFont.pixelSize());
    p.setFont(mono);
    label(overlay_.timecode, Qt::AlignLeft);
    p.setFont(labelFont);
    label(overlay_.format, Qt::AlignRight);
}
