#pragma once

#include <QByteArray>
#include <QObject>

class CanvasTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void documentRoundTripsJsonCanvas();
    void documentValidatesSpec();
    void backendAddMoveResizeUndoRedo();
    void backendSavesAndLoadsWithInjectedPicker();
    void backendHitTestsEdgesAndPorts();
    void backendWatchesExternalFileChanges();
    void backendRejectsLossyCanvas_data();
    void backendRejectsLossyCanvas();
    void documentPreservesExtensionsWithOmittedArrays();
    void backendAutoSavesWhenBacked();
    void backendSelectsGroupWithContents();
    void backendSnapsAndEmitsAlignmentGuides();
    void backendDragsGroupWithContents();
    void backendBranchesFromPort();
    void backendCopiesAndPastesCanvasAndText();
    void backendAlignsAndTidiesLayout();
    void backendSearchesNodesAndAdjustsZOrder();
    void backendDropsExternalFilesAndUrls();
    void backendDebouncedAutoSaveOnMutation();
    void themeFallsBack();
    void themeReadsAccent();
    void themeReadsFullPaletteAndLightMode();
    void themeFollowsHyprlandRounding();
    void translatorFallsBackToEnglish();
    void translatorFollowsTheLanguageFile();
    void translatorPicksPluralForms();
    void qmlMainLoadsAndRendersOffscreen();
    void qmlMainLoadsWithoutWarnings();
    void qmlEdgeDragCreatesEdge();
    void qmlQuickBranchOnEmptyDrop();
    void qmlResizeFromEdgesAndCornersWithoutPriorSelection();
    void richContentDetectsIframesAndHtmlBlocks();
    void richContentRendersMarkdownTablesWikilinksAndEmbeds();
    void richContentBuildsLiveWebDocumentWithUnwrappedHtmlBlocks();
    void richContentExtractsMarkdownSubpathAndBlockId();
    void backendActivatesFileAndWikiLinks();
    void backendWatchesLinkedFilesLive();
    void qmlRichCardsLoadWithoutWarnings();
    void richContentTogglesMarkdownTasks();
    void backendTogglesTaskUndoRedoAndAutoSaves();
    void qmlClickChecklistTogglesWithoutEditing();
    void backendFuzzySearchRanksMatches();
    void qmlSearchNextPrevNavigatesMatches();
    void qmlTabQuickBranchAndFineNudge();
    void backendReloadPreservesSurvivingSelection();
    void themeCardSurfaceAndSelectionColors();
    void richContentUsesSoftTranslucentCodeBackground();
    void qmlLinkCardInteractiveMode();
    void qmlUniformCardAndGroupSurfacesWithColoredOutlines();
    void qmlWheelZoomsAndCtrlWheelPans();
    void richContentCheckboxesUseIdenticalFixedMetrics();
    void qmlFloatingHeaderWidthHeightAndFocus();
    void backendDuplicateSpacingAndOffset();
    void backendTidyCanvasClampsDeoverlapsAndReroutes();
    void qmlCtrlDragDuplicateGhostAndTidyButton();
    void liveMarkdownHighlighterHidesAndRevealsSyntax();
    void markdownBlockOpsMovesRangesAndUndoes();
    void qmlLiveMarkdownEditorWiresCursorAndHandle();
    void liveMarkdownNestedBoldCodeAndPerRowChecklist();
    void markdownBlockOpsLayoutAndSmartLists();
    void qmlEditModeAndViewModeVisualRegression();
    void backendUndoThenNewEditStaysDirtyAndAutoSaves();
    void backendSaveDetectsExternalDiskModification();
    void backendTidyCanvasStrictWeakOrderingNestedAndMembership();
    void backendModelInsertRemoveSignalOrder();
    void backendEmptyGroupUsesExplicitCoordinates();
    void backendReverseEdgeKeepsSingleArrowDirection();
    void documentValidationChecksIntegersColorAndBackgroundStyle();
    void backendSavePausesWhenCliHoldsCanonicalLock();
    void qmlLiveMarkdownEditorSkipsFencedChecklists();
    void backendTrustStorePersistenceAndGating();
    void backendDuplicateClonesInternalEdgesOnly();
    void backendFlushEditorsSignal();
    void qmlWatcherPreservesActiveInlineDraftOnExternalEdit();
    void qmlNewAndCloseFlushActiveInlineDraftBeforeDirtyCheck();
    void qmlTilingResizeRefitsUntilUserNavigates();
    void backendForgetTrustAndFocusPlaceholder();
    void qmlConflictBannerAndNarrowToolbar();
    void qmlLiveMarkdownEditorRightClickPreservesSelection();
    void backendObsidianVaultPathResolution();
    void backendUnifiedPasteAndMediaSizing();
    void qmlEdgeToEdgeMediaCardAndFocusVideo();
    void backendCollectExternalAssetsAndDedup();
    void qmlExternalAssetPillsAndNarrowToolbar();

private:
    static void write(const QString &path, const QByteArray &contents);
};
