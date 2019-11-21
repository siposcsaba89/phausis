#include "image_preview_form.h"
#include "ui_image_preview_form.h"
#include <QDebug>

ImagePreviewForm::ImagePreviewForm(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::Form)
{
    ui->setupUi(this);
    ui->image_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    this->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    //ui->image_label->setScaledContents(true);
}

ImagePreviewForm::~ImagePreviewForm()
{
    delete ui;
}

void ImagePreviewForm::setImage(rl::RawFileLoader * loader)
{
    QSize lab_s = ui->image_label->size();
    int prev_w, prev_h;
    loader->getPreviewSize(prev_w, prev_h, lab_s.width());

    cv::Mat img;
    loader->readPreview(img, 300);

    QImage image = QImage((uchar*)img.data, img.cols, img.rows, (int)img.step, QImage::Format_RGB888);
    QImage scaled = image.scaled(lab_s, Qt::KeepAspectRatio);
    qDebug() << scaled.size();
    qDebug() << lab_s;
    ui->image_label->setPixmap(QPixmap::fromImage(scaled));
    //static int i = 0;

    //ui->image_label->setText(("almamam" + std::to_string(i++)).c_str());
    lab_s = ui->image_label->size();
    qDebug() << lab_s;
    qDebug() << this->size();

    qDebug() << "bingo";
}
