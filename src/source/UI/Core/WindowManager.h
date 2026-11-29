#ifndef _NEWUIMANAGER_H_
#define _NEWUIMANAGER_H_

#pragma once

#pragma warning(disable : 4786)
#include <string>
#include <vector>
#include <map>
#include <algorithm>

#include "UI/Core/WindowObject.h"
#include "UI/Core/WindowSortMemo.h"

namespace mu::ui::window
{
    class CManager
    {
        typedef std::vector<CObject*> type_vector_uibase;
        typedef std::map<DWORD, CObject*> type_map_uibase;

        type_vector_uibase	m_vecUI;		//. for rendering and updating
        type_map_uibase		m_mapUI;		//. for managing

        CObject* m_pActiveMouseUIObj, * m_pActiveKeyUIObj;
        // The window that took the left press held now (UpdateMouseEvent()), or null.
        CObject* m_pLeftPressOwner = nullptr;

        bool TrackLeftPress();
        bool HoldsShownWindow(const CObject* pUIObj) const;
        using WindowOrderMemo = WindowSortMemo<CObject*>;
        // Sorts m_vecUI by `compare`, which orders by `key` (descending when `descending`), when it is not in
        // that order already; `memo` remembers the last sort for that order (per-frame cost).
        void SortWindows(bool (*compare)(IObject*, IObject*), float (IObject::*key)(), bool descending,
                         WindowOrderMemo& memo);
        WindowOrderMemo m_layerDepthSort, m_layerDepthReverseSort, m_keyEventSort;
        std::vector<float> m_sortKeys;

        // The per-call copies of m_vecUI the loops walk, kept for their capacity.
        type_vector_uibase m_vecMouseScratch, m_vecKeyScratch, m_vecRenderScratch;

    public:
        using UnitsFor = UI::Scaling::Transform (*)(int windowWidth, int windowHeight);

    private:
        // The space every window's callbacks run in: what MeasureText() and native 2D drawing use.
        UnitsFor m_unitsFor = &UI::Scaling::TypographyUnitsTransform;

    public:
        CManager();
        ~CManager();

        void AddUIObj(DWORD dwKey, CObject* pUIObj);
        void RemoveUIObj(DWORD dwKey);
        void RemoveUIObj(CObject* pUIObj);
        void RemoveAllUIObjs();

        void ReleaseAllUIObj();

        // The windows' measuring space (TypographyUnitsTransform() unless the owner sets one).
        void SetUnits(UnitsFor unitsFor);
        UI::Scaling::Transform MeasuringUnits() const;

        CObject* FindUIObj(DWORD dwKey);
        CObject* FindUIObjByRelatedWnd(HWND hWnd) const;

        bool UpdateMouseEvent();
        bool UpdateKeyEvent();
        bool Update();
        bool Render();

        CObject* GetActiveMouseUIObj();
        CObject* GetActiveKeyUIObj();
        void ResetActiveUIObj();

        // After UpdateMouseEvent(): whether the pointer lies on another window than pUIObj, the one
        // that kept the pointer on top of it -- pUIObj then shows no tooltip under it.
        bool IsPointerOnOtherWindow(const CObject* pUIObj) const;
        // Whether the pointer lies on a shown window drawn under pUIObj (the box the workspace places).
        bool IsPointerOnWindowUnder(CObject* pUIObj) const;
        // Whether a window point lies on any shown window's placed box: also where its panel takes no
        // pointer events but its own code still holds the pointer (an event's timer, the bag's grid).
        bool IsPointOnWindow(float x, float y) const;

        bool IsInterfaceVisible(DWORD dwKey);
        bool IsInterfaceEnabled(DWORD dwKey);

        void ShowInterface(DWORD dwKey, bool bShow = true);

        void EnableInterface(DWORD dwKey, bool bEnable = true);
        void ShowAllInterfaces(bool bShow = true);
        void EnableAllInterfaces(bool bEnable = true);


    protected:
        static bool CompareLayerDepth(IObject* pObj1, IObject* pObj2);
        static bool CompareLayerDepthReverse(IObject* pObj1, IObject* pObj2);
        static bool CompareKeyEventOrder(IObject* pObj1, IObject* pObj2);
    };
}

#endif // _NEWUIMANAGER_H_
