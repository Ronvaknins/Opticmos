#pragma once

#include "core/Preview.h"

#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>

// Live channel preview rendered on the GPU: three 8-bit planes are uploaded as
// textures and a fragment shader converts YUV to RGB. Status overlays (REC,
// NO SIGNAL, timecode) are painted on top with QPainter.
class PreviewWidget : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    struct Overlay {
        QString message;       // Centered banner ("NO SIGNAL"), empty for none
        QString detail;        // Smaller line under the banner
        QColor messageColor;
        bool recording = false;
        QString timecode;      // Bottom-left
        QString format;        // Bottom-right
        bool operator==(const Overlay&) const = default;
    };

    explicit PreviewWidget(QWidget* parent = nullptr);
    ~PreviewWidget() override;

    void setImage(const opticmos::PreviewImagePtr& image);
    void setOverlay(const Overlay& overlay);

    QSize sizeHint() const override { return {480, 270}; }

protected:
    void initializeGL() override;
    void paintGL() override;

private:
    void uploadPlanes();
    void paintOverlay(QPainter& p);
    QRect imageRect() const;
    void releaseGL();

    QOpenGLShaderProgram program_;
    GLuint textures_[3] = {0, 0, 0};
    bool glReady_ = false;
    bool useRedFormat_ = false;
    int texW_ = 0;
    int texH_ = 0;
    uint64_t uploadedSeq_ = 0;
    opticmos::PreviewImagePtr image_;
    Overlay overlay_;
};
