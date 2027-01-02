#include "graphcontainer.h"
#include "constants.h"
#include <QVBoxLayout>
#include <QLabel>
#include <QFont>
#include <QLinearGradient>

int title_label_size = 20;

GraphContainer::GraphContainer(const QString& title, const QString& unit, QWidget* parent)
    : QFrame(parent), m_unit(unit) {

    setObjectName("GraphCard");
    setStyleSheet(
        "QFrame#GraphCard {"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
        "              stop:0 rgba(30,41,59,200), stop:1 rgba(10,16,30,225));"
        "  border: 1px solid rgba(255,255,255,40);"
        "  border-radius: 24px;"
        "}");

    setupUI(title);
}

void GraphContainer::setupUI(const QString& title) {
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(6);

    // --- Τίτλος ---
    titleLabel = new QLabel(title.toUpper(), this);
    titleLabel->setAlignment(Qt::AlignCenter);
    QFont tf("Segoe UI", title_label_size, QFont::DemiBold);
    tf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    titleLabel->setFont(tf);
    titleLabel->setStyleSheet("color: rgba(203,213,225,230); border: none; background: transparent;");
    layout->addWidget(titleLabel);

    // --- Plot: διάφανο, ώστε να φαίνεται η κάρτα ---
    customPlot = new QCustomPlot(this);
    customPlot->setBackground(QBrush(Qt::transparent));
    customPlot->axisRect()->setBackground(QBrush(Qt::transparent));
    customPlot->setStyleSheet("background: transparent; border: none;");
    customPlot->setAttribute(Qt::WA_TranslucentBackground);

    // --- Γραμμή + gradient γέμισμα ---
    customPlot->addGraph();
    QColor lineColor(THEME_COLOR);
    customPlot->graph(0)->setPen(QPen(lineColor, 2.5));

    QLinearGradient fill(0, 0, 0, 1);
    fill.setCoordinateMode(QGradient::ObjectBoundingMode);
    QColor top = lineColor;    top.setAlpha(90);
    QColor bottom = lineColor; bottom.setAlpha(0);
    fill.setColorAt(0, top);
    fill.setColorAt(1, bottom);
    customPlot->graph(0)->setBrush(QBrush(fill));

    // --- Τρέχουσα τιμή μέσα στο γράφημα ---
    valueLabel = new QCPItemText(customPlot);
    valueLabel->setPositionAlignment(Qt::AlignTop | Qt::AlignLeft);
    valueLabel->position->setType(QCPItemPosition::ptAxisRectRatio);
    valueLabel->position->setCoords(0.02, 0.02);
    valueLabel->setText("0.00 " + m_unit);
    valueLabel->setFont(QFont("Segoe UI", 18, QFont::Bold));
    valueLabel->setColor(Qt::white);
    valueLabel->setPadding(QMargins(6, 4, 6, 4));

    // --- Άξονες: λεπτοί, απαλό γκρι ---
    const QColor axisColor(148, 163, 184);
    const QFont  tickFont("Segoe UI", 10);

    for (QCPAxis* ax : { customPlot->xAxis, customPlot->yAxis }) {
        ax->setBasePen(QPen(QColor(255, 255, 255, 40), 1));
        ax->setTickPen(Qt::NoPen);
        ax->setSubTickPen(Qt::NoPen);
        ax->setTickLabelColor(axisColor);
        ax->setLabelColor(axisColor);
        ax->setTickLabelFont(tickFont);
        ax->setTickLength(0, 0);
        ax->setSubTickLength(0, 0);
    }

    customPlot->xAxis->grid()->setVisible(false);
    customPlot->yAxis->grid()->setVisible(true);
    customPlot->yAxis->grid()->setPen(QPen(QColor(255, 255, 255, 28), 1, Qt::DotLine));
    customPlot->yAxis->grid()->setSubGridVisible(false);
    customPlot->yAxis->grid()->setZeroLinePen(Qt::NoPen);

    layout->addWidget(customPlot, 1);
}

void GraphContainer::addDataPoint(double time, double value) {
    if (!customPlot) return;

    data_value = value;
    valueLabel->setText(QString::number(data_value, 'f', 2) + " " + m_unit);

    customPlot->graph(0)->addData(time, value);
    customPlot->graph(0)->rescaleValueAxis(true);

    customPlot->xAxis->setRange(time, 10, Qt::AlignRight);
    customPlot->replot();
}

void GraphContainer::setFullData(const QVector<double>& xData, const QVector<double>& yData) {
    if (!customPlot) return;

    if (xData.isEmpty() || yData.isEmpty()) {
        if (customPlot->graphCount() > 0) {
            customPlot->graph(0)->data()->clear();
        }
        if (valueLabel) {
            valueLabel->setText("0.00 " + m_unit);
        }
        customPlot->replot();
        return;
    }

    customPlot->graph(0)->setData(xData, yData);
    customPlot->graph(0)->rescaleAxes();

    customPlot->xAxis->scaleRange(1.1, customPlot->xAxis->range().center());
    customPlot->yAxis->scaleRange(1.1, customPlot->yAxis->range().center());

    if (valueLabel) {
        valueLabel->setText(QString::number(yData.last(), 'f', 2) + " " + m_unit);
    }

    customPlot->replot();
}

void GraphContainer::setTitle(const QString& title) {
    if (titleLabel) titleLabel->setText(title.toUpper());
}

void GraphContainer::setAxisLabels(const QString& xLabel, const QString& yLabel) {
    if (customPlot) {
        customPlot->xAxis->setLabel(xLabel);
        customPlot->yAxis->setLabel(yLabel);
        customPlot->replot();
    }
}

void GraphContainer::addSecondaryData(const QVector<double>& x, const QVector<double>& y, const QString& name) {
    if (!customPlot) return;

    if (customPlot->graphCount() < 2) {
        customPlot->addGraph();
        customPlot->graph(1)->setPen(QPen(QColor("#fbbf24"), 2.2, Qt::DashLine));
        customPlot->graph(1)->setBrush(Qt::NoBrush);

        customPlot->legend->setBrush(QColor(255, 255, 255, 18));
        customPlot->legend->setBorderPen(QPen(QColor(255, 255, 255, 40), 1));
        customPlot->legend->setTextColor(QColor(226, 232, 240));
        customPlot->legend->setFont(QFont("Segoe UI", 10));
        customPlot->axisRect()->insetLayout()->setInsetAlignment(0, Qt::AlignTop | Qt::AlignRight);
    }

    customPlot->graph(1)->setName(name);
    customPlot->graph(1)->setData(x, y);
    customPlot->legend->setVisible(!x.isEmpty());

    // Ξαναϋπολογισμός των αξόνων ώστε να χωράνε και οι δύο καμπύλες
    customPlot->rescaleAxes();
    customPlot->xAxis->scaleRange(1.1, customPlot->xAxis->range().center());
    customPlot->yAxis->scaleRange(1.1, customPlot->yAxis->range().center());
    customPlot->replot();
}

void GraphContainer::configureTuningPlot(const QString& primaryName,
    const QString& secondaryName,
    const QColor& secondaryColor,
    bool showClemencyBand) {
    if (!customPlot) return;

    customPlot->graph(0)->setName(primaryName);

    // Graph 1: Setpoint (ή Error στο κάτω διάγραμμα)
    while (customPlot->graphCount() < 2) customPlot->addGraph();
    customPlot->graph(1)->setName(secondaryName);
    customPlot->graph(1)->setPen(QPen(secondaryColor, 2.2, Qt::DashLine));
    customPlot->graph(1)->setBrush(Qt::NoBrush);

    // Graph 2 & 3 (προαιρετικά): Upper / Lower Clemency Band
    if (showClemencyBand) {
        while (customPlot->graphCount() < 4) customPlot->addGraph();

        QPen bandPen(QColor(251, 191, 36, 90), 1.0, Qt::DotLine);
        customPlot->graph(2)->setPen(bandPen);
        customPlot->graph(2)->setBrush(QBrush(QColor(251, 191, 36, 22)));
        customPlot->graph(2)->setChannelFillGraph(customPlot->graph(3));
        customPlot->graph(2)->removeFromLegend();

        customPlot->graph(3)->setPen(bandPen);
        customPlot->graph(3)->setBrush(Qt::NoBrush);
        customPlot->graph(3)->removeFromLegend();
    }

    customPlot->legend->setVisible(true);
    customPlot->legend->setBrush(QColor(15, 23, 42, 170));
    customPlot->legend->setBorderPen(QPen(QColor(255, 255, 255, 40), 1));
    customPlot->legend->setTextColor(QColor(226, 232, 240));
    customPlot->legend->setFont(QFont("Segoe UI", 9));
    customPlot->axisRect()->insetLayout()->setInsetAlignment(0, Qt::AlignTop | Qt::AlignRight);
    customPlot->replot();
}

void GraphContainer::addTuningDataPoint(double time, double primaryVal, double secondaryVal,
    double clemency, double windowSec) {
    if (!customPlot) return;

    data_value = primaryVal;
    valueLabel->setText(QString::number(primaryVal, 'f', 2) + " " + m_unit);

    customPlot->graph(0)->addData(time, primaryVal);
    if (customPlot->graphCount() > 1) {
        customPlot->graph(1)->addData(time, secondaryVal);
    }
    if (customPlot->graphCount() >= 4) {
        customPlot->graph(2)->addData(time, secondaryVal + clemency);
        customPlot->graph(3)->addData(time, secondaryVal - clemency);
    }

    const double cutoff = time - (windowSec + 5.0);
    for (int i = 0; i < customPlot->graphCount(); ++i) {
        customPlot->graph(i)->data()->removeBefore(cutoff);
    }

    customPlot->xAxis->setRange(time, windowSec, Qt::AlignRight);
    customPlot->yAxis->rescale(true);
    customPlot->yAxis->scaleRange(1.15, customPlot->yAxis->range().center());
    customPlot->replot(QCustomPlot::rpQueuedReplot);
}

void GraphContainer::clearData() {
    if (!customPlot) return;
    for (int i = 0; i < customPlot->graphCount(); ++i) {
        customPlot->graph(i)->data()->clear();
    }
    if (valueLabel) valueLabel->setText("0.00 " + m_unit);
    customPlot->replot();
}

void GraphContainer::setUnit(const QString& unit) {
    m_unit = unit;
    if (valueLabel) valueLabel->setText(QString::number(data_value, 'f', 2) + " " + m_unit);
}