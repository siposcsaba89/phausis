#include "image_preview_form.h"
#include "ui_image_preview_form.h"

ImagePreviewForm::ImagePreviewForm(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::Form)
{
    ui->setupUi(this);
}

ImagePreviewForm::~ImagePreviewForm()
{
    delete ui;
}
