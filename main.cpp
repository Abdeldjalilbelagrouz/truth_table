// Truth table app.
// Page 0: choose "number" or "function".
// Page 1: input (binary vector OR formula with operator buttons).
// Page 2: the truth table (QTableWidget) + SDNF / SKNF.
// Page 3: full semantic tree, the reduced BDD built from it (below), then SDNF / SKNF.
//         Convention: solid line = 1 (left), dashed line = 0 (right).
//         Leaves read left to right = the function vector (last row ... row 0).
// Page 4: evaluation of F (through the BDD and the Zhegalkin polynomial) for values typed by the
//         user, Zhegalkin polynomial (triangle method), dual function and its SDNF.
// Parsing / table construction are in logic.h (no Qt inside).
//
// No Q_OBJECT is used (only lambdas), so no moc step is needed for this file.
#include <QApplication>
#include <QAbstractItemView>
#include <QBrush>
#include <QColor>
#include <QFont>
#include <QGraphicsEllipseItem>
#include <QGraphicsLineItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QPainter>
#include <QPen>
#include <QPlainTextEdit>
#include <functional>
#include <QHeaderView>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

#include "logic.h"

namespace {

// ---- All operator symbols live here: change a symbol in one place only.
struct OpDef {
    const char* text;  // inserted in the formula (UTF-8)
    const char* tip;   // tooltip
};
const OpDef OPS[] = {
    {"\xC2\xAC", "NOT"},                      // ¬
    {"\xE2\x88\xA7", "AND"},                  // ∧
    {"\xE2\x88\xA8", "OR"},                   // ∨
    {"\xE2\x8A\x95", "XOR"},                  // ⊕
    {"\xE2\x89\xA1", "XNOR (equivalence)"},   // ≡
    {"\xE2\x86\x91", "NAND"},                 // ↑
    {"\xE2\x86\x93", "NOR"},                  // ↓
    {"\xE2\x86\x92", "a \xE2\x86\x92 b : if a then b"},  // →
    {"\xE2\x86\x90", "a \xE2\x86\x90 b : if b then a"},  // ←
};
const char VARS[] = {'x', 'y', 'z', 'm'};

QString opText(const OpDef& op) { return QString::fromUtf8(op.text); }

// number of variables for a binary vector length, 0 if the length is invalid
int bitsToVars(int len) {
    switch (len) {
        case 2: return 1;
        case 4: return 2;
        case 8: return 3;
        case 16: return 4;
    }
    return 0;
}

QString varList(int n) {
    QStringList l;
    for (int i = 0; i < n; ++i) l << QString(QChar(VARS[i]));
    return l.join(",");
}

// drawing constants (BDD page)
constexpr double NODE_R = 16;
constexpr double TERM_W = 30;
constexpr double TERM_H = 24;
constexpr double LEVEL_H = 90;
constexpr double GAP = 64;

}  // namespace

class MainWindow : public QWidget {
public:
    MainWindow() {
        setWindowTitle("Truth Table");
        setMinimumSize(640, 380);
        resize(900, 520);
        auto* root = new QVBoxLayout(this);
        stack_ = new QStackedWidget;
        root->addWidget(stack_);
        stack_->addWidget(buildChoicePage());  // index 0
        stack_->addWidget(buildInputPage());   // index 1
        stack_->addWidget(buildResultPage());  // index 2
        stack_->addWidget(buildBddPage());     // index 3
        stack_->addWidget(buildEvalPage());    // index 4
        stack_->setCurrentIndex(0);
    }

private:
    // ------------------------------------------------------------ page 0
    QWidget* buildChoicePage() {
        auto* page = new QWidget;
        auto* lay = new QVBoxLayout(page);

        auto* title = new QLabel("What do you want to enter?");
        title->setStyleSheet("font-size:20px; font-weight:bold;");

        rbNumber_ = new QRadioButton("A number (binary vector or decimal number)");
        rbFunction_ = new QRadioButton("A function (formula)");

        lay->addStretch();
        lay->addWidget(title);
        lay->addSpacing(12);
        lay->addWidget(rbNumber_);
        lay->addWidget(rbFunction_);
        lay->addStretch();

        auto* quit = new QPushButton("Quit");
        next1_ = new QPushButton("Next");
        next1_->setEnabled(false);  // nothing chosen yet

        auto* nav = new QHBoxLayout;
        nav->addWidget(quit);
        nav->addStretch();
        nav->addWidget(next1_);
        lay->addLayout(nav);

        connect(quit, &QPushButton::clicked, qApp, &QApplication::quit);

        auto refreshNext1 = [this] {
            next1_->setEnabled(rbNumber_->isChecked() || rbFunction_->isChecked());
        };
        connect(rbNumber_, &QRadioButton::toggled, this, refreshNext1);
        connect(rbFunction_, &QRadioButton::toggled, this, refreshNext1);

        connect(next1_, &QPushButton::clicked, this, [this] {
            numberBox_->setVisible(rbNumber_->isChecked());
            functionBox_->setVisible(rbFunction_->isChecked());
            refreshInputPage();
            stack_->setCurrentIndex(1);
        });
        return page;
    }

    // ------------------------------------------------------------ page 1
    QWidget* buildInputPage() {
        auto* page = new QWidget;
        auto* lay = new QVBoxLayout(page);

        numberBox_ = buildNumberBox();
        functionBox_ = buildFunctionBox();
        lay->addWidget(numberBox_);
        lay->addWidget(functionBox_);
        lay->addStretch();

        auto* back = new QPushButton("Back");
        auto* quit = new QPushButton("Quit");
        next2_ = new QPushButton("Next");
        next2_->setEnabled(false);

        auto* nav = new QHBoxLayout;
        nav->addWidget(quit);
        nav->addStretch();
        nav->addWidget(back);
        nav->addWidget(next2_);
        lay->addLayout(nav);

        connect(quit, &QPushButton::clicked, qApp, &QApplication::quit);
        connect(back, &QPushButton::clicked, this, [this] {
            binEdit_->clear();
            decEdit_->clear();
            funcEdit_->clear();
            varsCombo_->setCurrentIndex(0);
            stack_->setCurrentIndex(0);
        });
        connect(next2_, &QPushButton::clicked, this, [this] { goToResult(); });
        return page;
    }

    QWidget* buildNumberBox() {
        auto* box = new QWidget;
        auto* lay = new QVBoxLayout(box);

        // input format: binary vector or decimal number
        auto* top = new QHBoxLayout;
        top->addWidget(new QLabel("Input format:"));
        numMode_ = new QComboBox;
        numMode_->addItems({"Binary vector", "Decimal number"});
        top->addWidget(numMode_);
        top->addStretch();
        lay->addLayout(top);

        // binary input
        binWidget_ = new QWidget;
        auto* bl = new QVBoxLayout(binWidget_);
        bl->setContentsMargins(0, 0, 0, 0);
        bl->addWidget(new QLabel("Enter the function as a binary vector (2, 4, 8 or 16 digits):"));
        binEdit_ = new QLineEdit;
        binEdit_->setPlaceholderText("e.g. 1010000000101001");
        binEdit_->setValidator(new QRegularExpressionValidator(QRegularExpression("[01]{0,16}"), this));
        bl->addWidget(binEdit_);

        // decimal input (converted to binary, padded with zeros to 2^n digits)
        decWidget_ = new QWidget;
        auto* dl = new QVBoxLayout(decWidget_);
        dl->setContentsMargins(0, 0, 0, 0);
        auto* drow = new QHBoxLayout;
        drow->addWidget(new QLabel("Number of variables:"));
        decVars_ = new QComboBox;
        decVars_->addItems({"f(x)", "f(x,y)", "f(x,y,z)", "f(x,y,z,m)"});
        decVars_->setCurrentIndex(3);
        drow->addWidget(decVars_);
        drow->addStretch();
        dl->addLayout(drow);
        dl->addWidget(new QLabel("Enter the function as a decimal number:"));
        decEdit_ = new QLineEdit;
        decEdit_->setPlaceholderText("e.g. 41001");
        decEdit_->setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]{0,5}"), this));
        dl->addWidget(decEdit_);
        decWidget_->setVisible(false);

        binInfo_ = new QLabel;
        lay->addWidget(binWidget_);
        lay->addWidget(decWidget_);
        lay->addWidget(binInfo_);

        connect(numMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
            binWidget_->setVisible(numMode_->currentIndex() == 0);
            decWidget_->setVisible(numMode_->currentIndex() == 1);
            refreshInputPage();
        });
        connect(decVars_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this] { refreshInputPage(); });
        connect(binEdit_, &QLineEdit::textChanged, this, [this] { refreshInputPage(); });
        connect(decEdit_, &QLineEdit::textChanged, this, [this] { refreshInputPage(); });
        return box;
    }

    QWidget* buildFunctionBox() {
        auto* box = new QWidget;
        auto* lay = new QVBoxLayout(box);

        // number of variables
        auto* top = new QHBoxLayout;
        top->addWidget(new QLabel("Number of variables:"));
        varsCombo_ = new QComboBox;
        // index 0 is only a placeholder; real choices are indexes 1..4 (= number of variables)
        varsCombo_->addItems({"Choose the function", "f(x)", "f(x,y)", "f(x,y,z)", "f(x,y,z,m)"});
        if (auto* m = qobject_cast<QStandardItemModel*>(varsCombo_->model()))
            m->item(0)->setEnabled(false);  // placeholder cannot be re-selected
        varsCombo_->setCurrentIndex(0);
        top->addWidget(varsCombo_);
        top->addStretch();
        lay->addLayout(top);

        // formula edit
        funcEdit_ = new QLineEdit;
        funcEdit_->setPlaceholderText("Type or use the buttons below");
        lay->addWidget(funcEdit_);

        // variable buttons
        auto* varRow = new QHBoxLayout;
        for (int i = 0; i < 4; ++i) {
            auto* b = new QPushButton(QString(QChar(VARS[i])));
            varButtons_.push_back(b);
            varRow->addWidget(b);
            connect(b, &QPushButton::clicked, this, [this, b] { insertText(b->text()); });
        }
        auto* lp = new QPushButton("(");
        auto* rp = new QPushButton(")");
        varRow->addWidget(lp);
        varRow->addWidget(rp);
        toolButtons_ << lp << rp;
        connect(lp, &QPushButton::clicked, this, [this] { insertText("("); });
        connect(rp, &QPushButton::clicked, this, [this] { insertText(")"); });
        varRow->addStretch();
        lay->addLayout(varRow);

        // operator buttons
        auto* opRow = new QHBoxLayout;
        for (const OpDef& op : OPS) {
            auto* b = new QPushButton(opText(op));
            b->setToolTip(QString::fromUtf8(op.tip));
            opRow->addWidget(b);
            toolButtons_ << b;
            connect(b, &QPushButton::clicked, this, [this, b] { insertText(b->text()); });
        }
        auto* bs = new QPushButton(QString::fromUtf8("\xE2\x8C\xAB"));  // backspace symbol
        auto* clr = new QPushButton("C");
        bs->setToolTip("Backspace");
        clr->setToolTip("Clear");
        opRow->addWidget(bs);
        opRow->addWidget(clr);
        toolButtons_ << bs << clr;
        opRow->addStretch();
        lay->addLayout(opRow);
        connect(bs, &QPushButton::clicked, this, [this] {
            funcEdit_->backspace();
            funcEdit_->setFocus();
        });
        connect(clr, &QPushButton::clicked, this, [this] {
            funcEdit_->clear();
            funcEdit_->setFocus();
        });

        funcInfo_ = new QLabel;
        lay->addWidget(funcInfo_);

        connect(funcEdit_, &QLineEdit::textChanged, this, [this] { refreshInputPage(); });
        connect(varsCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this] { refreshInputPage(); });
        return box;
    }

    void insertText(const QString& t) {
        funcEdit_->insert(t);
        funcEdit_->setFocus();
    }

    // ------------------------------------------------------------ validation
    int functionVars() const { return varsCombo_->currentIndex(); }  // 0 = nothing chosen yet

    // Full check with the real parser (priorities: NOT, AND, OR, then the others left to right).
    bool functionLooksValid(QString* err) const {
        if (functionVars() == 0) {
            *err = "Choose the function first.";
            return false;
        }
        tt::Table t;
        std::string e;
        if (!tt::buildTable(funcEdit_->text().toStdU32String(), functionVars(), t, e)) {
            *err = QString::fromUtf8(e.c_str());
            return false;
        }
        err->clear();
        return true;
    }

    // Binary vector of the number mode (typed in binary, or converted from decimal and padded
    // with leading zeros to 2^n digits). Empty string if the input is invalid.
    QString numberBits() const {
        if (numMode_->currentIndex() == 0)
            return bitsToVars(binEdit_->text().size()) ? binEdit_->text() : QString();
        bool ok = false;
        const qulonglong v = decEdit_->text().toULongLong(&ok);
        const int len = 1 << (decVars_->currentIndex() + 1);  // 2, 4, 8 or 16 digits
        if (!ok || v >= (1ULL << len)) return QString();
        return QString::number(v, 2).rightJustified(len, '0');
    }

    void refreshInputPage() {
        // variable buttons follow the combo box
        const bool chosen = functionVars() > 0;
        for (int i = 0; i < varButtons_.size(); ++i) varButtons_[i]->setVisible(i < functionVars());
        funcEdit_->setEnabled(chosen);  // cannot type before choosing the function
        for (QPushButton* b : toolButtons_) b->setEnabled(chosen);

        // number box info
        int n = 0;
        if (numMode_->currentIndex() == 0) {
            const int len = binEdit_->text().size();
            n = bitsToVars(len);
            if (len == 0)
                binInfo_->setText("Type 2, 4, 8 or 16 digits (0 or 1).");
            else if (n == 0)
                binInfo_->setText(QString("Length %1: it must be 2, 4, 8 or 16.").arg(len));
            else
                binInfo_->setText(
                    QString("OK: %1 variable(s) -> f(%2), %3 rows.").arg(n).arg(varList(n)).arg(1 << n));
        } else {
            const QString bits = numberBits();
            n = bitsToVars(bits.size());
            const int len = 1 << (decVars_->currentIndex() + 1);
            if (decEdit_->text().isEmpty())
                binInfo_->setText("Type a decimal number.");
            else if (n == 0)
                binInfo_->setText(QString("The number does not fit in %1 bits (maximum %2).")
                                      .arg(len)
                                      .arg(QString::number((1ULL << len) - 1)));
            else
                binInfo_->setText(QString("OK: %1 = %2 in binary (%3 digits) -> f(%4).")
                                      .arg(decEdit_->text())
                                      .arg(bits)
                                      .arg(len)
                                      .arg(varList(n)));
        }

        // function box info
        QString err;
        const bool fOk = functionLooksValid(&err);
        funcInfo_->setText(fOk ? "OK" : err);

        // Next button
        const bool numberMode = rbNumber_->isChecked();
        next2_->setEnabled(numberMode ? (n != 0) : fOk);
    }

    // ------------------------------------------------------------ page 2
    QWidget* buildResultPage() {
        auto* page = new QWidget;
        auto* lay = new QVBoxLayout(page);

        // navigation bar at the top, so it is always visible
        auto* back = new QPushButton(QString::fromUtf8("\xE2\x97\x80  Back (edit the function)"));
        auto* nextBdd = new QPushButton(QString::fromUtf8("Next: BDD  \xE2\x96\xB6"));
        auto* quit = new QPushButton("Quit");
        auto* nav = new QHBoxLayout;
        nav->addWidget(back);
        nav->addStretch();
        nav->addWidget(nextBdd);
        nav->addWidget(quit);
        lay->addLayout(nav);

        resultTitle_ = new QLabel;
        resultTitle_->setStyleSheet("font-size:16px; font-weight:bold;");
        resultTitle_->setWordWrap(true);
        lay->addWidget(resultTitle_);

        table_ = new QTableWidget;
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionMode(QAbstractItemView::NoSelection);
        lay->addWidget(table_, 1);

        resultInfo_ = new QLabel;
        resultInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        resultInfo_->setWordWrap(true);
        lay->addWidget(resultInfo_);

        forms_ = new QPlainTextEdit;
        forms_->setReadOnly(true);
        forms_->setMaximumHeight(150);
        lay->addWidget(forms_);

        connect(quit, &QPushButton::clicked, qApp, &QApplication::quit);
        connect(nextBdd, &QPushButton::clicked, this, [this] { enterBddPage(); });
        // back to the input page, keeping what was typed so it can be corrected
        connect(back, &QPushButton::clicked, this, [this] { stack_->setCurrentIndex(1); });
        return page;
    }

    // SDNF / SKNF text, shared by the table page and the BDD page
    QString formsText(const tt::Table& t) const {
        const std::string forms = "SDNF:  " + tt::sdnf(t) + "\n\nSKNF:  " + tt::sknf(t) +
                                  "\n\nF = 1 on rows: " + tt::rowsWhere(t, 1) +
                                  "      F = 0 on rows: " + tt::rowsWhere(t, 0);
        return QString::fromUtf8(forms.c_str());
    }

    void showTable(const tt::Table& t, const QString& title) {
        tableData_ = t;
        const int n = t.n;
        const int rows = 1 << n;
        const int nCols = n + int(t.cols.size());

        QStringList headers;
        for (const auto& v : t.varNames) headers << QString::fromUtf8(v.c_str());
        for (const auto& h : t.titles) headers << QString::fromUtf8(h.c_str());

        table_->clear();
        table_->setRowCount(rows);
        table_->setColumnCount(nCols);
        table_->setHorizontalHeaderLabels(headers);
        QStringList rowLabels;
        for (int r = 0; r < rows; ++r) rowLabels << QString::number(r);
        table_->setVerticalHeaderLabels(rowLabels);

        for (int r = 0; r < rows; ++r) {
            for (int v = 0; v < n; ++v) setCell(r, v, (r >> (n - 1 - v)) & 1, false);
            for (size_t c = 0; c < t.cols.size(); ++c)
                setCell(r, n + int(c), t.cols[c][r], c + 1 == t.cols.size());
        }
        table_->resizeColumnsToContents();

        const QString bits = QString::fromStdString(tt::vectorString(t));
        const qulonglong dec = bits.toULongLong(nullptr, 2);
        resultTitle_->setText(title);
        resultInfo_->setText(QString("Vector (last row ... row 0): %1    decimal: %2").arg(bits).arg(dec));
        forms_->setPlainText(formsText(t));
        stack_->setCurrentIndex(2);
    }

    void setCell(int row, int col, int value, bool isF) {
        auto* item = new QTableWidgetItem(QString::number(value));
        item->setTextAlignment(Qt::AlignCenter);
        if (isF) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
            item->setBackground(QBrush(QColor(255, 244, 200)));
            item->setForeground(QBrush(QColor(0, 0, 0)));
        }
        table_->setItem(row, col, item);
    }

    // Number mode: the vector is read left to right and fills the table from the
    // last row up to row 0. Function mode: the parser builds all the columns.
    void goToResult() {
        if (rbNumber_->isChecked()) {
            const QString bits = numberBits();
            const int n = bitsToVars(bits.size());
            const tt::Table t = tt::tableFromVector(bits.toStdString(), n);
            QString title = QString("f(%1) given by the vector %2").arg(varList(n)).arg(bits);
            if (numMode_->currentIndex() == 1) title += QString("  (decimal %1)").arg(decEdit_->text());
            showTable(t, title);
        } else {
            tt::Table t;
            std::string err;
            if (!tt::buildTable(funcEdit_->text().toStdU32String(), functionVars(), t, err)) {
                funcInfo_->setText(QString::fromUtf8(err.c_str()));
                return;
            }
            showTable(t, QString("f(%1) = %2").arg(varList(functionVars())).arg(funcEdit_->text().trimmed()));
        }
    }

    // ------------------------------------------------------------ page 3 (tree + BDD + SDNF/SKNF)
    QWidget* buildBddPage() {
        auto* page = new QWidget;
        auto* lay = new QVBoxLayout(page);

        auto* back = new QPushButton(QString::fromUtf8("\xE2\x97\x80  Back (truth table)"));
        auto* nextEval =
            new QPushButton(QString::fromUtf8("Next: evaluate / Zhegalkin / dual  \xE2\x96\xB6"));
        auto* quit = new QPushButton("Quit");
        auto* nav = new QHBoxLayout;
        nav->addWidget(back);
        nav->addStretch();
        nav->addWidget(nextEval);
        nav->addWidget(quit);
        lay->addLayout(nav);

        auto* opts = new QHBoxLayout;
        opts->addWidget(new QLabel("Variable order:"));
        orderCombo_ = new QComboBox;
        opts->addWidget(orderCombo_, 1);
        lay->addLayout(opts);

        bddInfo_ = new QLabel;
        bddInfo_->setWordWrap(true);
        lay->addWidget(bddInfo_);

        scene_ = new QGraphicsScene(this);
        view_ = new QGraphicsView(scene_);
        view_->setRenderHint(QPainter::Antialiasing);
        view_->setBackgroundBrush(QBrush(Qt::white));  // readable in dark themes too
        lay->addWidget(view_, 1);

        // SDNF / SKNF under the diagrams
        bddForms_ = new QPlainTextEdit;
        bddForms_->setReadOnly(true);
        bddForms_->setMaximumHeight(130);
        lay->addWidget(bddForms_);

        connect(quit, &QPushButton::clicked, qApp, &QApplication::quit);
        connect(back, &QPushButton::clicked, this, [this] { stack_->setCurrentIndex(2); });
        connect(nextEval, &QPushButton::clicked, this, [this] { enterEvalPage(); });
        connect(orderCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this] { drawDiagram(); });
        return page;
    }

    static QString orderText(const std::vector<int>& order) {
        QStringList l;
        for (int v : order) l << QString(QChar(VARS[v]));
        return l.join(" < ");
    }

    // Fill the order list (all n! orders, with their BDD size) and select the smallest.
    void enterBddPage() {
        const int n = tableData_.n;
        const std::vector<int>& f = tableData_.cols.back();
        orders_ = tt::allOrders(n);

        std::vector<int> sizes;
        int bestIdx = 0, bestSize = 1 << 30;
        for (size_t i = 0; i < orders_.size(); ++i) {
            const int sz = tt::buildBdd(f, n, orders_[i]).size();
            sizes.push_back(sz);
            if (sz < bestSize) {
                bestSize = sz;
                bestIdx = int(i);
            }
        }
        orderCombo_->blockSignals(true);
        orderCombo_->clear();
        for (size_t i = 0; i < orders_.size(); ++i) {
            QString text = QString("%1   -   %2 node(s)").arg(orderText(orders_[i])).arg(sizes[i]);
            if (sizes[i] == bestSize) text += "   (smallest)";
            orderCombo_->addItem(text);
        }
        orderCombo_->setCurrentIndex(bestIdx);
        orderCombo_->blockSignals(false);

        bddForms_->setPlainText(formsText(tableData_));
        stack_->setCurrentIndex(3);
        drawDiagram();
    }

    // Top: the full semantic tree. Below it: the reduced BDD built from that tree.
    void drawDiagram() {
        scene_->clear();
        xBase_ = 0;
        yBase_ = 0;
        const int idx = orderCombo_->currentIndex();
        if (idx < 0 || tableData_.cols.empty()) return;
        const int n = tableData_.n;
        const std::vector<int>& f = tableData_.cols.back();
        const std::vector<int>& order = orders_[idx];

        // 1) semantic tree
        addTitle(0, -50, "Semantic tree (all variables)");
        double nextX = 0;
        treeRec(f, n, order, 0, 0, nextX);
        const double treeCenter = (nextX - GAP) / 2;

        // 2) reduced BDD, centered under the tree
        const double bddTop = n * LEVEL_H + 110;
        addTitle(0, bddTop - 50, "Reduced BDD (built from the tree above)");
        xBase_ = treeCenter;
        yBase_ = bddTop;
        const tt::Bdd b = drawBdd(f, n, order);
        xBase_ = 0;
        yBase_ = 0;

        bddInfo_->setText(QString("Semantic tree: %1 leaves. Reduced BDD: %2 non-terminal node(s). "
                                  "Solid line = 1, dashed line = 0. Leaves left to right = vector %3.")
                              .arg(1 << n)
                              .arg(b.size())
                              .arg(QString::fromStdString(tt::vectorString(tableData_))));
        view_->setSceneRect(scene_->itemsBoundingRect().adjusted(-30, -30, 30, 30));
    }

    void addTitle(double x, double y, const QString& text) {
        auto* t = scene_->addSimpleText(text);
        QFont f = t->font();
        f.setBold(true);
        f.setPointSize(f.pointSize() + 2);
        t->setFont(f);
        t->setBrush(QBrush(Qt::black));
        t->setPos(x, y);
    }

    // Full decision tree. Left child = value 1 (solid), right child = value 0 (dashed),
    // so the leaves read left to right give the vector. Returns the x of the node it drew.
    double treeRec(const std::vector<int>& f, int n, const std::vector<int>& order, int level, int row,
                   double& nextX) {
        const double y = level * LEVEL_H;
        if (level == n) {
            const double x = nextX;
            nextX += GAP;
            addNode(x, y, QString::number(f[row]), true);
            return x;
        }
        const int v = order[level];
        const double xh = treeRec(f, n, order, level + 1, row | (1 << (n - 1 - v)), nextX);  // 1 (left)
        const double xl = treeRec(f, n, order, level + 1, row, nextX);                        // 0 (right)
        const double x = (xl + xh) / 2;
        const bool childIsLeaf = (level + 1 == n);
        addEdge(x, y, xh, y + LEVEL_H, childIsLeaf, 1);
        addEdge(x, y, xl, y + LEVEL_H, childIsLeaf, 0);
        addNode(x, y, QString(QChar(VARS[v])), false);
        return x;
    }

    tt::Bdd drawBdd(const std::vector<int>& f, int n, const std::vector<int>& order) {
        const tt::Bdd b = tt::buildBdd(f, n, order);

        std::vector<int> levelOfVar(n, 0);
        for (int l = 0; l < n; ++l) levelOfVar[order[l]] = l;
        auto levelOf = [&](int id) { return id < 2 ? n : levelOfVar[b.nodes[id].var]; };

        // collect the reachable nodes level by level (1-arc first = left, then 0-arc)
        std::vector<std::vector<int>> levels(n + 1);
        std::vector<bool> seen(b.nodes.size(), false);
        std::function<void(int)> visit = [&](int id) {
            if (seen[id]) return;
            seen[id] = true;
            levels[levelOf(id)].push_back(id);
            if (id >= 2) {
                visit(b.nodes[id].hi);
                visit(b.nodes[id].lo);
            }
        };
        visit(b.root);
        // terminals: 1 on the left, 0 on the right
        std::sort(levels[n].begin(), levels[n].end(), [](int a, int c) { return a > c; });

        std::vector<double> px(b.nodes.size(), 0), py(b.nodes.size(), 0);
        for (int l = 0; l <= n; ++l) {
            const int cnt = int(levels[l].size());
            for (int k = 0; k < cnt; ++k) {
                px[levels[l][k]] = (k - (cnt - 1) / 2.0) * GAP * 1.8;
                py[levels[l][k]] = l * LEVEL_H;
            }
        }
        for (int id = 2; id < int(b.nodes.size()); ++id) {
            if (!seen[id]) continue;
            const int lo = b.nodes[id].lo, hi = b.nodes[id].hi;
            addEdge(px[id], py[id], px[hi], py[hi], hi < 2, 1);
            addEdge(px[id], py[id], px[lo], py[lo], lo < 2, 0);
        }
        for (int id = 0; id < int(b.nodes.size()); ++id) {
            if (!seen[id]) continue;
            if (id < 2)
                addNode(px[id], py[id], QString::number(id), true);
            else
                addNode(px[id], py[id], QString(QChar(VARS[b.nodes[id].var])), false);
        }
        return b;
    }

    void addNode(double x, double y, const QString& text, bool terminal) {
        x += xBase_;
        y += yBase_;
        if (terminal) {
            auto* r = scene_->addRect(x - TERM_W / 2, y - TERM_H / 2, TERM_W, TERM_H, QPen(Qt::black),
                                      QBrush(QColor(220, 235, 255)));
            r->setZValue(2);
        } else {
            auto* e = scene_->addEllipse(x - NODE_R, y - NODE_R, 2 * NODE_R, 2 * NODE_R, QPen(Qt::black),
                                         QBrush(QColor(255, 244, 200)));
            e->setZValue(2);
        }
        auto* t = scene_->addSimpleText(text);
        t->setBrush(QBrush(Qt::black));
        const QRectF br = t->boundingRect();
        t->setPos(x - br.width() / 2, y - br.height() / 2);
        t->setZValue(3);
    }

    // arc from a circle node (x1, y1) to (x2, y2); solid = value 1, dashed = value 0
    void addEdge(double x1, double y1, double x2, double y2, bool toTerminal, int label) {
        x1 += xBase_;
        x2 += xBase_;
        y1 += yBase_;
        y2 += yBase_;
        QPen pen(Qt::black);
        pen.setWidthF(1.3);
        if (label == 0) pen.setStyle(Qt::DashLine);
        const double startY = y1 + NODE_R;
        const double endY = y2 - (toTerminal ? TERM_H / 2 : NODE_R);
        auto* line = scene_->addLine(x1, startY, x2, endY, pen);
        line->setZValue(1);

        auto* t = scene_->addSimpleText(QString::number(label));
        t->setBrush(QBrush(label == 0 ? QColor(180, 0, 0) : QColor(0, 110, 0)));
        t->setPos((x1 + x2) / 2 + (label == 1 ? -16 : 6), (startY + endY) / 2 - 10);
        t->setZValue(3);
    }

    // ------------------------------------------------------------ page 4 (evaluation, Zhegalkin, dual)
    QWidget* buildEvalPage() {
        auto* page = new QWidget;
        auto* lay = new QVBoxLayout(page);

        auto* back = new QPushButton(QString::fromUtf8("\xE2\x97\x80  Back (BDD)"));
        auto* quit = new QPushButton("Quit");
        auto* nav = new QHBoxLayout;
        nav->addWidget(back);
        nav->addStretch();
        nav->addWidget(quit);
        lay->addLayout(nav);

        // user input: value of every variable
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel("Values of the variables:"));
        for (int i = 0; i < 4; ++i) {
            auto* lbl = new QLabel(QString(QChar(VARS[i])) + " =");
            auto* c = new QComboBox;
            c->addItems({"0", "1"});
            evalLabels_.push_back(lbl);
            evalCombos_.push_back(c);
            row->addWidget(lbl);
            row->addWidget(c);
            connect(c, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                    [this] { computeEval(); });
        }
        row->addStretch();
        lay->addLayout(row);

        evalInfo_ = new QLabel;
        evalInfo_->setWordWrap(true);
        evalInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        evalInfo_->setStyleSheet("font-size:14px; font-weight:bold;");
        lay->addWidget(evalInfo_);

        extraText_ = new QPlainTextEdit;
        extraText_->setReadOnly(true);
        extraText_->setFont(QFont("monospace"));
        lay->addWidget(extraText_, 1);

        connect(quit, &QPushButton::clicked, qApp, &QApplication::quit);
        connect(back, &QPushButton::clicked, this, [this] { stack_->setCurrentIndex(3); });
        return page;
    }

    void enterEvalPage() {
        const int n = tableData_.n;
        const std::vector<int>& f = tableData_.cols.back();
        for (int i = 0; i < 4; ++i) {
            evalLabels_[i]->setVisible(i < n);
            evalCombos_[i]->setVisible(i < n);
            evalCombos_[i]->blockSignals(true);
            evalCombos_[i]->setCurrentIndex(0);
            evalCombos_[i]->blockSignals(false);
        }

        // Zhegalkin polynomial (triangle method)
        const std::vector<int> coef = tt::zhegalkinCoeffs(f);
        std::string txt = "ZHEGALKIN POLYNOMIAL (triangle method, top row = F by rows 0..last)\n";
        txt += tt::zhegalkinTriangle(f);
        txt += "Left edge (coefficients a0, a1, ...): ";
        for (int c : coef) txt += char('0' + c);
        txt += "\nP = " + tt::zhegalkinString(coef, n) + "\n\n";

        // dual function
        const tt::Table d = tt::dualTable(tableData_);
        txt += "DUAL FUNCTION  F*(x) = NOT F(NOT x)\n";
        for (int i = 0; i < n; ++i) txt += tt::utf8(tt::VARS[i]) + " ";
        txt += "| F  F*\n";
        for (int r = 0; r < (1 << n); ++r) {
            for (int v = 0; v < n; ++v) txt += std::string(1, char('0' + tt::bitOfRow(r, n, v))) + " ";
            txt += "| " + std::string(1, char('0' + f[r])) + "  " +
                   std::string(1, char('0' + d.cols.back()[r])) + "\n";
        }
        txt += "Vector of F* (last row ... row 0): " + tt::vectorString(d) + "\n";
        txt += "SDNF of F*: " + tt::sdnf(d) + "\n";
        extraText_->setPlainText(QString::fromUtf8(txt.c_str()));

        stack_->setCurrentIndex(4);
        computeEval();
    }

    // value of F for the typed inputs: through the BDD (chosen order), through the
    // Zhegalkin polynomial, and directly from the table (check)
    void computeEval() {
        if (tableData_.cols.empty()) return;
        const int n = tableData_.n;
        const std::vector<int>& f = tableData_.cols.back();
        std::vector<int> in(4, 0);
        int row = 0;
        for (int v = 0; v < n; ++v) {
            in[v] = evalCombos_[v]->currentIndex();
            row |= in[v] << (n - 1 - v);
        }
        const int idx = std::max(0, orderCombo_->currentIndex());
        const tt::Bdd b = tt::buildBdd(f, n, orders_[idx]);
        const int viaBdd = b.eval(in);
        const int viaZh = tt::zhegalkinEval(tt::zhegalkinCoeffs(f), n, in);
        evalInfo_->setText(QString("Row %1:  BDD (%2) -> %3     Zhegalkin -> %4     table -> %5   %6")
                               .arg(row)
                               .arg(orderText(orders_[idx]))
                               .arg(viaBdd)
                               .arg(viaZh)
                               .arg(f[row])
                               .arg((viaBdd == f[row] && viaZh == f[row]) ? "(all equal)" : "(MISMATCH!)"));
    }

    // ------------------------------------------------------------ members
    QStackedWidget* stack_ = nullptr;
    QRadioButton* rbNumber_ = nullptr;
    QRadioButton* rbFunction_ = nullptr;
    QPushButton* next1_ = nullptr;
    QPushButton* next2_ = nullptr;
    QWidget* numberBox_ = nullptr;
    QWidget* functionBox_ = nullptr;
    QLineEdit* binEdit_ = nullptr;
    QLineEdit* decEdit_ = nullptr;
    QComboBox* numMode_ = nullptr;
    QComboBox* decVars_ = nullptr;
    QWidget* binWidget_ = nullptr;
    QWidget* decWidget_ = nullptr;
    QLineEdit* funcEdit_ = nullptr;
    QLabel* binInfo_ = nullptr;
    QLabel* funcInfo_ = nullptr;
    QLabel* resultTitle_ = nullptr;
    QLabel* resultInfo_ = nullptr;
    QTableWidget* table_ = nullptr;
    QPlainTextEdit* forms_ = nullptr;
    QPlainTextEdit* bddForms_ = nullptr;
    QComboBox* orderCombo_ = nullptr;
    QLabel* bddInfo_ = nullptr;
    QGraphicsScene* scene_ = nullptr;
    QGraphicsView* view_ = nullptr;
    double xBase_ = 0;  // offset used to draw the BDD below the tree
    double yBase_ = 0;
    tt::Table tableData_;
    std::vector<std::vector<int>> orders_;
    QComboBox* varsCombo_ = nullptr;
    QVector<QPushButton*> varButtons_;
    QVector<QPushButton*> toolButtons_;  // parentheses, operators, backspace, clear
    // page 4
    QVector<QComboBox*> evalCombos_;
    QVector<QLabel*> evalLabels_;
    QLabel* evalInfo_ = nullptr;
    QPlainTextEdit* extraText_ = nullptr;
};

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    MainWindow w;
    w.showMaximized();  // fits the screen, so the buttons are always visible
    return app.exec();
}
