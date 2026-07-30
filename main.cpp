#include <QApplication>
#include <QMainWindow>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QWidget>
#include <QFileDialog>
#include <QMessageBox>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QMenu>
#include <QAction>
#include <QTimer>
#include <iostream>

// OpenCASCADE Headers - Core & Visualisation
#include <Aspect_DisplayConnection.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <V3d_Viewer.hxx>
#include <V3d_View.hxx>
#include <AIS_InteractiveContext.hxx>
#include <Aspect_NeutralWindow.hxx>
#include <TopoDS_Shape.hxx>
#include <AIS_Shape.hxx>
#include <Quantity_Color.hxx>
#include <Quantity_NameOfColor.hxx>
#include <TopLoc_Location.hxx>

// OpenCASCADE Topologie & Inspection
#include <TopExp_Explorer.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>

// OpenCASCADE XCAF (Structure d'assemblage & noms)
#include <STEPCAFControl_Reader.hxx>
#include <TDocStd_Document.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <TDF_Label.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDataStd_Name.hxx>

Q_DECLARE_METATYPE(Handle(AIS_InteractiveObject))
Q_DECLARE_METATYPE(TopoDS_Shape)

enum CurrentAction {
    Action_None,
    Action_Rotation,
    Action_Pan
};

// --- Fonction utilitaire pour extraire proprement le nom d'un Label XCAF ---
QString getNodeName(const TDF_Label& label, Handle(XCAFDoc_ShapeTool) shapeTool) {
    Handle(TDataStd_Name) nameAttr;

    // 1. Chercher le nom directement sur le Label courant
    if (label.FindAttribute(TDataStd_Name::GetID(), nameAttr)) {
        TCollection_ExtendedString extName = nameAttr->Get();
        std::string strName = TCollection_AsciiString(extName).ToCString();
        if (!strName.empty() && strName.find("NAU") == std::string::npos) {
            return QString::fromUtf8(strName.c_str());
        }
    }

    // 2. Si c'est un composant/instance, chercher le nom sur la forme référée
    TDF_Label referredLabel;
    if (shapeTool->GetReferredShape(label, referredLabel)) {
        if (referredLabel.FindAttribute(TDataStd_Name::GetID(), nameAttr)) {
            TCollection_ExtendedString extName = nameAttr->Get();
            std::string strName = TCollection_AsciiString(extName).ToCString();
            if (!strName.empty()) {
                return QString::fromUtf8(strName.c_str());
            }
        }
    }

    // 3. Fallback si aucun nom n'est défini dans la CAO
    return QString("Pièce sans nom");
}

// --- Composant Widget de rendu OpenCASCADE ---
class OcctWidget : public QWidget {
    Q_OBJECT
public:
    explicit OcctWidget(QWidget* parent = nullptr) 
        : QWidget(parent), m_currentAction(Action_None) 
    {
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_PaintOnScreen);
        setMouseTracking(true);

        Handle(Aspect_DisplayConnection) dispConn = new Aspect_DisplayConnection();
        Handle(OpenGl_GraphicDriver) driver = new OpenGl_GraphicDriver(dispConn);

        m_viewer = new V3d_Viewer(driver);
        m_viewer->SetDefaultLights();
        m_viewer->SetLightOn();

        m_view = m_viewer->CreateView();
        m_context = new AIS_InteractiveContext(m_viewer);
    }

    Handle(AIS_InteractiveContext) getContext() const { return m_context; }
    Handle(V3d_View) getView() const { return m_view; }

    void highlightObject(Handle(AIS_InteractiveObject) obj) {
        clearSubHighlight();

        if (!m_selectedObject.IsNull()) {
            m_context->UnsetColor(m_selectedObject, Standard_False);
        }

        m_selectedObject = obj;

        if (!m_selectedObject.IsNull()) {
            m_context->SetColor(m_selectedObject, Quantity_Color(Quantity_NOC_RED), Standard_False);
        }

        m_context->UpdateCurrentViewer();
    }

    void highlightSubShape(const TopoDS_Shape& subShape) {
        clearSubHighlight();
        if (!m_selectedObject.IsNull()) {
            m_context->UnsetColor(m_selectedObject, Standard_False);
            m_selectedObject = nullptr;
        }

        if (!subShape.IsNull()) {
            m_highlightedSubShape = new AIS_Shape(subShape);
            m_highlightedSubShape->SetColor(Quantity_Color(Quantity_NOC_RED));
            
            if (subShape.ShapeType() == TopAbs_EDGE) {
                m_highlightedSubShape->SetWidth(3.0);
            }

            m_context->Display(m_highlightedSubShape, Standard_False);
        }

        m_context->UpdateCurrentViewer();
    }

    void clearSubHighlight() {
        if (!m_highlightedSubShape.IsNull()) {
            m_context->Remove(m_highlightedSubShape, Standard_False);
            m_highlightedSubShape = nullptr;
        }
    }

    void fitAll() {
        if (!m_view.IsNull() && !m_view->Window().IsNull()) {
            m_view->FitAll();
            m_view->Redraw();
        }
    }

protected:
    QPaintEngine* paintEngine() const override { return nullptr; }

    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        if (m_view->Window().IsNull()) {
            Handle(Aspect_NeutralWindow) window = new Aspect_NeutralWindow();
            window->SetNativeHandle((Aspect_Drawable)winId());
            window->SetSize(width(), height());

            m_view->SetWindow(window);
            m_view->SetBackgroundColor(Quantity_NOC_BLACK);
            m_view->MustBeResized();
        }
    }

    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (!m_view.IsNull() && !m_view->Window().IsNull()) {
            Handle(Aspect_NeutralWindow) window = Handle(Aspect_NeutralWindow)::DownCast(m_view->Window());
            if (!window.IsNull()) {
                window->SetSize(width(), height());
            }
            m_view->MustBeResized();
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        m_pressedPos = event->pos();

        int posX = static_cast<int>(event->position().x());
        int posY = static_cast<int>(event->position().y());

        if (event->button() == Qt::LeftButton) {
            m_currentAction = Action_Rotation;
            m_view->StartRotation(posX, posY);
        } 
        else if (event->button() == Qt::RightButton) {
            m_currentAction = Action_Pan;
        }
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (event->button() == Qt::RightButton) {
            fitAll();
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        int posX = static_cast<int>(event->position().x());
        int posY = static_cast<int>(event->position().y());

        if (m_currentAction == Action_Rotation) {
            m_view->Rotation(posX, posY);
        } 
        else if (m_currentAction == Action_Pan) {
            m_view->Pan(posX - m_pressedPos.x(), m_pressedPos.y() - posY);
            m_pressedPos = event->pos();
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        Q_UNUSED(event);
        m_currentAction = Action_None;
    }

    void wheelEvent(QWheelEvent* event) override {
        int posX = static_cast<int>(event->position().x());
        int posY = static_cast<int>(event->position().y());

        if (event->angleDelta().y() > 0) {
            m_view->ZoomAtPoint(posX - 15, posY - 15, posX + 15, posY + 15);
        } else if (event->angleDelta().y() < 0) {
            m_view->ZoomAtPoint(posX + 15, posY + 15, posX - 15, posY - 15);
        }
    }

private:
    Handle(V3d_Viewer) m_viewer;
    Handle(V3d_View) m_view;
    Handle(AIS_InteractiveContext) m_context;
    Handle(AIS_InteractiveObject) m_selectedObject;
    Handle(AIS_Shape) m_highlightedSubShape;

    CurrentAction m_currentAction;
    QPoint m_pressedPos;
};

// --- Construction de la sous-arborescence topologique (Faces -> Lignes -> Points) ---
void buildTopologyTree(QTreeWidgetItem* shapeItem, const TopoDS_Shape& shape) {
    int faceIdx = 1;

    for (TopExp_Explorer expFace(shape, TopAbs_FACE); expFace.More(); expFace.Next()) {
        TopoDS_Face face = TopoDS::Face(expFace.Current());

        QTreeWidgetItem* faceItem = new QTreeWidgetItem(shapeItem);
        faceItem->setText(0, QString("Face %1").arg(faceIdx++));
        faceItem->setData(0, Qt::UserRole, QVariant::fromValue(TopoDS_Shape(face)));

        int edgeIdx = 1;
        for (TopExp_Explorer expEdge(face, TopAbs_EDGE); expEdge.More(); expEdge.Next()) {
            TopoDS_Edge edge = TopoDS::Edge(expEdge.Current());

            QTreeWidgetItem* edgeItem = new QTreeWidgetItem(faceItem);
            edgeItem->setText(0, QString("Ligne/Courbe %1").arg(edgeIdx++));
            edgeItem->setData(0, Qt::UserRole, QVariant::fromValue(TopoDS_Shape(edge)));

            int vertexIdx = 1;
            for (TopExp_Explorer expVertex(edge, TopAbs_VERTEX); expVertex.More(); expVertex.Next()) {
                TopoDS_Vertex vertex = TopoDS::Vertex(expVertex.Current());

                QTreeWidgetItem* vertexItem = new QTreeWidgetItem(edgeItem);
                vertexItem->setText(0, QString("Point %1").arg(vertexIdx++));
                vertexItem->setData(0, Qt::UserRole, QVariant::fromValue(TopoDS_Shape(vertex)));
            }
        }
    }
}

// --- Fenêtre Secondaire pour afficher une pièce isolée ---
class SubWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit SubWindow(const TopoDS_Shape& shape, const QString& title, QWidget* parent = nullptr) 
        : QMainWindow(parent), m_shape(shape), m_pieceTitle(title)
    {
        setWindowTitle("Pièce isolée : " + title);
        resize(1000, 650);
        setAttribute(Qt::WA_DeleteOnClose);

        QWidget* centralWidget = new QWidget(this);
        QHBoxLayout* layout = new QHBoxLayout(centralWidget);

        m_treeWidget = new QTreeWidget(this);
        m_treeWidget->setHeaderLabel("Topologie de la pièce");
        m_treeWidget->setMaximumWidth(300);

        m_occtWidget = new OcctWidget(this);

        layout->addWidget(m_treeWidget);
        layout->addWidget(m_occtWidget);
        setCentralWidget(centralWidget);

        connect(m_treeWidget, &QTreeWidget::itemSelectionChanged, this, &SubWindow::onTreeSelectionChanged);
    }

protected:
    void showEvent(QShowEvent* event) override {
        QMainWindow::showEvent(event);

        if (!m_shape.IsNull()) {
            TopoDS_Shape localShape = m_shape;
            localShape.Location(TopLoc_Location());

            QTreeWidgetItem* rootItem = new QTreeWidgetItem(m_treeWidget);
            rootItem->setText(0, m_pieceTitle);
            
            Handle(AIS_Shape) aisShape = new AIS_Shape(localShape);
            aisShape->SetDisplayMode(AIS_Shaded);
            m_occtWidget->getContext()->Display(aisShape, Standard_True);
            
            rootItem->setData(0, Qt::UserRole, QVariant::fromValue(Handle(AIS_InteractiveObject)(aisShape)));

            buildTopologyTree(rootItem, localShape);

            QTimer::singleShot(50, m_occtWidget, &OcctWidget::fitAll);
        }
    }

private slots:
    void onTreeSelectionChanged() {
        QList<QTreeWidgetItem*> selectedItems = m_treeWidget->selectedItems();
        if (selectedItems.isEmpty()) {
            m_occtWidget->highlightObject(nullptr);
            return;
        }

        QTreeWidgetItem* selectedItem = selectedItems.first();
        QVariant data = selectedItem->data(0, Qt::UserRole);

        if (data.canConvert<Handle(AIS_InteractiveObject)>()) {
            m_occtWidget->highlightObject(data.value<Handle(AIS_InteractiveObject)>());
        } 
        else if (data.canConvert<TopoDS_Shape>()) {
            m_occtWidget->highlightSubShape(data.value<TopoDS_Shape>());
        } 
        else {
            m_occtWidget->highlightObject(nullptr);
        }
    }

private:
    OcctWidget* m_occtWidget;
    QTreeWidget* m_treeWidget;
    TopoDS_Shape m_shape;
    QString m_pieceTitle;
};

// --- Fenêtre Principale ---
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr) : QMainWindow(parent) {
        QWidget* centralWidget = new QWidget(this);
        QVBoxLayout* mainLayout = new QVBoxLayout(centralWidget);

        m_openButton = new QPushButton("Ouvrir un fichier .STEP", this);
        mainLayout->addWidget(m_openButton);

        QHBoxLayout* contentLayout = new QHBoxLayout();
        
        m_treeWidget = new QTreeWidget(this);
        m_treeWidget->setHeaderLabel("Structure de l'assemblage");
        m_treeWidget->setMaximumWidth(350);
        m_treeWidget->setContextMenuPolicy(Qt::CustomContextMenu);

        m_occtWidget = new OcctWidget(this);

        contentLayout->addWidget(m_treeWidget);
        contentLayout->addWidget(m_occtWidget);

        mainLayout->addLayout(contentLayout);
        setCentralWidget(centralWidget);

        resize(1280, 800);

        connect(m_openButton, &QPushButton::clicked, this, &MainWindow::openStepFile);
        connect(m_treeWidget, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onTreeSelectionChanged);
        connect(m_treeWidget, &QTreeWidget::customContextMenuRequested, this, &MainWindow::onTreeContextMenu);
    }

private:
    void buildTreeAndDisplay(const TDF_Label& label, Handle(XCAFDoc_ShapeTool) shapeTool, QTreeWidgetItem* parentItem, TopLoc_Location currentLoc = TopLoc_Location(), int depth = 0) {
        
        // Extraction intelligente du nom réel de la pièce CAO
        QString nodeName = getNodeName(label, shapeTool);

        bool isAssembly  = shapeTool->IsAssembly(label);
        bool isComponent = shapeTool->IsComponent(label);
        bool isSimple    = shapeTool->IsSimpleShape(label);

        TopLoc_Location localLoc = shapeTool->GetLocation(label);
        TopLoc_Location combinedLoc = currentLoc.Multiplied(localLoc);

        QTreeWidgetItem* item = new QTreeWidgetItem();
        item->setText(0, nodeName);

        if (parentItem) {
            parentItem->addChild(item);
        } else {
            m_treeWidget->addTopLevelItem(item);
        }

        TDF_Label referredLabel;
        bool hasReference = isComponent && shapeTool->GetReferredShape(label, referredLabel);

        if (isSimple || (hasReference && !shapeTool->IsAssembly(referredLabel))) {
            TDF_Label targetLabel = hasReference ? referredLabel : label;
            TopoDS_Shape shape = shapeTool->GetShape(targetLabel);

            if (!shape.IsNull()) {
                shape.Location(combinedLoc);

                Handle(AIS_Shape) aisShape = new AIS_Shape(shape);
                aisShape->SetDisplayMode(AIS_Shaded);
                m_occtWidget->getContext()->Display(aisShape, Standard_False);

                Handle(AIS_InteractiveObject) io = aisShape;
                item->setData(0, Qt::UserRole, QVariant::fromValue(io));

                // Ajout de la topologie géométrique fine
                buildTopologyTree(item, shape);

                if (parentItem && !parentItem->data(0, Qt::UserRole).isValid()) {
                    parentItem->setData(0, Qt::UserRole, QVariant::fromValue(io));
                }
            }
        }

        TDF_LabelSequence children;
        if (isAssembly) {
            shapeTool->GetComponents(label, children);
        } else if (hasReference) {
            if (shapeTool->IsAssembly(referredLabel)) {
                shapeTool->GetComponents(referredLabel, children);
            } else {
                buildTreeAndDisplay(referredLabel, shapeTool, item, combinedLoc, depth + 1);
                return;
            }
        }

        for (Standard_Integer i = 1; i <= children.Length(); ++i) {
            buildTreeAndDisplay(children.Value(i), shapeTool, item, combinedLoc, depth + 1);
        }
    }

private slots:
    void openStepFile() {
        QString filePath = QFileDialog::getOpenFileName(this, "Ouvrir STEP", "", "Fichiers STEP (*.step *.stp)");
        if (filePath.isEmpty()) return;

        Handle(TDocStd_Document) doc = new TDocStd_Document("BinXCAF");

        STEPCAFControl_Reader reader;
        reader.SetColorMode(true);
        reader.SetNameMode(true);

        IFSelect_ReturnStatus status = reader.ReadFile(filePath.toUtf8().constData());
        if (status != IFSelect_RetDone) {
            QMessageBox::critical(this, "Erreur", "Impossible de lire le fichier STEP.");
            return;
        }

        if (!reader.Transfer(doc)) {
            QMessageBox::critical(this, "Erreur", "Échec du transfert vers le document XCAF.");
            return;
        }

        m_occtWidget->getContext()->RemoveAll(Standard_False);
        m_treeWidget->clear();

        Handle(XCAFDoc_ShapeTool) shapeTool = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
        TDF_LabelSequence rootLabels;
        shapeTool->GetFreeShapes(rootLabels);

        for (Standard_Integer i = 1; i <= rootLabels.Length(); ++i) {
            buildTreeAndDisplay(rootLabels.Value(i), shapeTool, nullptr, TopLoc_Location(), 0);
        }

        m_occtWidget->getContext()->UpdateCurrentViewer();
        m_occtWidget->fitAll();
    }

    void onTreeSelectionChanged() {
        QList<QTreeWidgetItem*> selectedItems = m_treeWidget->selectedItems();
        if (selectedItems.isEmpty()) {
            m_occtWidget->highlightObject(nullptr);
            return;
        }

        QTreeWidgetItem* selectedItem = selectedItems.first();
        QVariant data = selectedItem->data(0, Qt::UserRole);

        if (data.canConvert<Handle(AIS_InteractiveObject)>()) {
            m_occtWidget->highlightObject(data.value<Handle(AIS_InteractiveObject)>());
        } 
        else if (data.canConvert<TopoDS_Shape>()) {
            m_occtWidget->highlightSubShape(data.value<TopoDS_Shape>());
        } 
        else {
            m_occtWidget->highlightObject(nullptr);
        }
    }

    void onTreeContextMenu(const QPoint& pos) {
        QTreeWidgetItem* item = m_treeWidget->itemAt(pos);
        if (!item) return;

        bool isPartOfAssembly = (item->parent() != nullptr) || (item->childCount() > 0);
        if (!isPartOfAssembly) return;

        QVariant data = item->data(0, Qt::UserRole);
        if (!data.canConvert<Handle(AIS_InteractiveObject)>()) return;

        QMenu menu(this);
        QAction* openAction = menu.addAction("Ouvrir dans une nouvelle fenêtre");

        QAction* selectedAction = menu.exec(m_treeWidget->mapToGlobal(pos));

        if (selectedAction == openAction) {
            Handle(AIS_InteractiveObject) obj = data.value<Handle(AIS_InteractiveObject)>();
            Handle(AIS_Shape) aisShape = Handle(AIS_Shape)::DownCast(obj);

            if (!aisShape.IsNull()) {
                TopoDS_Shape shape = aisShape->Shape();
                
                SubWindow* subWin = new SubWindow(shape, item->text(0), nullptr);
                subWin->show();
            }
        }
    }

private:
    OcctWidget* m_occtWidget;
    QTreeWidget* m_treeWidget;
    QPushButton* m_openButton;
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    MainWindow window;
    window.setWindowTitle("Lecteur STEP - OpenCASCADE & Qt Tree");
    window.show();
    return app.exec();
}

#include "main.moc"