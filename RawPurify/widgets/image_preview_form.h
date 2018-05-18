#ifndef IMAGE_PREVIEW_FORM_H
#define IMAGE_PREVIEW_FORM_H

#include <QWidget>

namespace Ui {
class Form;
}

class ImagePreviewForm : public QWidget
{
    Q_OBJECT

public:
    explicit ImagePreviewForm(QWidget *parent = 0);
    ~ImagePreviewForm();

private:
    Ui::Form *ui;
};

#endif // IMAGE_PREVIEW_FORM_H
