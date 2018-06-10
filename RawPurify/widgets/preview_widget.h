#pragma once
#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <Eigen/Dense>

class PreviewWidget : public QOpenGLWidget, protected QOpenGLFunctions
{
    Q_OBJECT
public:
    PreviewWidget(QWidget *parent = 0);
    ~PreviewWidget();

    QSize minimumSizeHint() const override;
    QSize sizeHint() const override;
    void setTextureToDraw(GLuint texture_to_draw);
    ///helper functions
    const Eigen::Matrix3f T_Sensor_Preview(const Eigen::Vector2i & sensor_size) const;
    void cleanup();
    Eigen::Vector2i getPreviewSize(const Eigen::Vector2i & sensor_size);
signals:
    void glInitialized();

protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeGL(int width, int height) override;
    void mousePressEvent(QMouseEvent *event) override;
    //void mouseMoveEvent(QMouseEvent *event) override;

private:
    void setupVertexAttribs();

    QPoint m_lastPos;
    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_quad_vertices;
    QOpenGLBuffer m_quad_texture_idxs;
    QOpenGLShaderProgram *m_program;
    int m_texture_loc;

    GLuint m_texture_to_draw;
    Eigen::Vector2i m_prev_img_size_rounded = Eigen::Vector2i(0, 0);

};
