#include "stdafx.h"
#include "UI/Core/WindowManager.h"
#include "UI/Scaling/UITransform.h"
#include "Render/RmlUi/RmlUiRuntime.h"
#include "UI/RmlBridge/RmlPointer.h"

#include <RmlUi/Core/ElementDocument.h>

using namespace SEASON3B;
using namespace mu::ui::window;

mu::ui::window::CManager::CManager()
{
    m_pActiveMouseUIObj = NULL;
    m_pActiveKeyUIObj = NULL;
}

void mu::ui::window::CManager::SetUnits(UnitsFor unitsFor)
{
    m_unitsFor = unitsFor;
}

UI::Scaling::Transform mu::ui::window::CManager::MeasuringUnits() const
{
    return m_unitsFor(static_cast<int>(WindowWidth), static_cast<int>(WindowHeight));
}

mu::ui::window::CManager::~CManager()
{
    RemoveAllUIObjs();
}

void mu::ui::window::CManager::AddUIObj(DWORD dwKey, CObject* pUIObj)
{
    auto mi = m_mapUI.find(dwKey);
    if (mi == m_mapUI.end())
    {
        m_vecUI.push_back(pUIObj);
        m_mapUI.insert(type_map_uibase::value_type(dwKey, pUIObj));
    }
}

void mu::ui::window::CManager::RemoveUIObj(DWORD dwKey)
{
    auto mi = m_mapUI.find(dwKey);
    if (mi != m_mapUI.end())
    {
        auto vi = std::find(m_vecUI.begin(), m_vecUI.end(), (*mi).second);
        if (vi != m_vecUI.end())
        {
            m_vecUI.erase(vi);
        }
        m_mapUI.erase(mi);
    }
}

void mu::ui::window::CManager::RemoveUIObj(CObject* pUIObj)
{
    auto mi = m_mapUI.begin();
    for (; mi != m_mapUI.end(); mi++)
    {
        if ((*mi).second == pUIObj)
        {
            m_mapUI.erase(mi);
            break;
        }
    }

    auto vi = std::find(m_vecUI.begin(), m_vecUI.end(), pUIObj);
    if (vi != m_vecUI.end())
    {
        m_vecUI.erase(vi);
    }
}

void mu::ui::window::CManager::RemoveAllUIObjs()
{
#if defined(_DEBUG)

    {
        unsigned int uiUIManageCNT = m_mapUI.size();

        type_map_uibase::iterator mi = m_mapUI.begin();
        for (; mi != m_mapUI.end(); ++mi)
        {
            DWORD dwKey = (*mi).first;
            CObject* pUIObj = (*mi).second;
            if (pUIObj != NULL)
            {
                __TraceF(TEXT("UIKEY(%d) : mapUI \n"), uiUIManageCNT, dwKey);
            }
        }

        type_vector_uibase::iterator vi = m_vecUI.begin();
        for (; vi < m_vecUI.end(); ++vi)
        {
            CObject* pUIObj = (*vi);
            if (pUIObj != NULL)
            {
                __TraceF(TEXT("vecUI \n"), uiUIManageCNT);
            }
        }
    }

#endif // defined(_DEBUG)
    m_vecUI.clear();
    m_mapUI.clear();
}

CObject* mu::ui::window::CManager::FindUIObj(DWORD dwKey)
{
    auto mi = m_mapUI.find(dwKey);
    if (mi != m_mapUI.end())
        return (*mi).second;
    return NULL;
}

CObject* mu::ui::window::CManager::FindUIObjByRelatedWnd(HWND hWnd) const
{
    const auto result = std::find_if(m_vecUI.begin(), m_vecUI.end(),
                                     [hWnd](const CObject* object) { return object->GetRelatedWnd() == hWnd; });
    return result != m_vecUI.end() ? *result : nullptr;
}

// The left button's release belongs to the window that took its press. When that window has closed
// since -- the help's last hint row, a menu's Close -- the release acts nowhere: the window now under
// the pointer never had the press (CMyInventory took worn gear off on the help's close tap, with a
// finger and with the mouse). Returns whether this frame has a new left press, whose taker
// UpdateMouseEvent() keeps.
bool mu::ui::window::CManager::TrackLeftPress()
{
    if (IsRelease(VK_LBUTTON) && m_pLeftPressOwner != nullptr && !HoldsShownWindow(m_pLeftPressOwner))
        g_pNewKeyInput->SetKeyState(VK_LBUTTON, CNewKeyInput::KEY_NONE);
    if (!IsRepeat(VK_LBUTTON))
        m_pLeftPressOwner = nullptr;
    return IsPress(VK_LBUTTON);
}

bool mu::ui::window::CManager::HoldsShownWindow(const CObject* pUIObj) const
{
    return std::find(m_vecUI.begin(), m_vecUI.end(), pUIObj) != m_vecUI.end() && pUIObj->IsVisible();
}

void mu::ui::window::CManager::SortWindows(bool (*compare)(IObject*, IObject*), float (IObject::*key)(),
                                           bool descending, WindowOrderMemo& memo)
{
    // Four stable sorts a frame with three orders: Render()'s follows Update()'s and finds it in place; the
    // others undo each other every frame. Stable, so equal windows keep one order from frame to frame and each
    // order's memo hands back its last result for the same windows and keys instead of sorting again.
    // The keys are read once (per-frame cost).
    m_sortKeys.clear();
    for (CObject* window : m_vecUI)
    {
        m_sortKeys.push_back((window->*key)());
    }
    memo.Sort(m_vecUI, m_sortKeys, descending, compare);
}

bool mu::ui::window::CManager::UpdateMouseEvent()
{
    const UI::Scaling::ScopedActiveTransform units(MeasuringUnits());
    m_pActiveMouseUIObj = NULL;
    const bool leftPress = TrackLeftPress();

    SortWindows(CompareLayerDepthReverse, &IObject::GetLayerDepth, true, m_layerDepthReverseSort);
    // A copy, as before: a window's event may add or remove windows. Kept as a member so it keeps
    // its capacity instead of allocating every frame (per-frame cost).
    auto& vecUI = m_vecMouseScratch;
    vecUI.assign(m_vecUI.begin(), m_vecUI.end());

    auto vi = vecUI.begin();
    vi = vecUI.begin();
    for (; vi != vecUI.end(); vi++)
    {
        if ((*vi)->IsVisible())
        {
            CObject* obj_backup = (*vi);
            const bool bResult = (*vi)->UpdateMouseEvent();

            auto vi2 = std::find(vecUI.begin(), vecUI.end(), obj_backup);
            if (vi2 != vecUI.end())
            {
                vi = vi2;
            }
            else
            {
                break;
            }

            if (bResult == false)
            {
                m_pActiveMouseUIObj = *vi;
                if (leftPress)
                    m_pLeftPressOwner = *vi;
                return false;
            }
        }
    }

    return true;
}

bool mu::ui::window::CManager::UpdateKeyEvent()
{
    const UI::Scaling::ScopedActiveTransform units(MeasuringUnits());
    m_pActiveKeyUIObj = NULL;
    SortWindows(CompareKeyEventOrder, &IObject::GetKeyEventOrder, true, m_keyEventSort);

    // A copy kept as a member, see UpdateMouseEvent().
    auto& vecUI = m_vecKeyScratch;
    vecUI.assign(m_vecUI.begin(), m_vecUI.end());

    // A RmlUi field never takes Win32 focus. While the player types in one, or a control that takes
    // keys is focused, only the window that claims its document receives keys, so those keys never
    // trigger another window's hotkeys.
    const Rml::ElementDocument* typingIn = RmlUiRuntime::Instance().GetKeyOwningDocument();
    const HWND hFocus = GetFocus();

    auto vi = vecUI.begin();
    for (; vi != vecUI.end(); vi++)
    {
        HWND hRelatedWnd = (*vi)->GetRelatedWnd();
        if (NULL == hRelatedWnd)
        {
            hRelatedWnd = g_hWnd;
        }

        const bool receives = typingIn != nullptr ? (*vi)->TakesTypingFrom(typingIn) : hFocus == hRelatedWnd;
        if ((*vi)->IsEnabled() && receives)
        {
            const bool result = (*vi)->UpdateKeyEvent();
            if (false == result)
            {
                m_pActiveKeyUIObj = (*vi);
                return false; //. stop calling UpdateKeyEvent functions
            }
        }
    }
    return true;
}

bool mu::ui::window::CManager::Update()
{
    const UI::Scaling::ScopedActiveTransform units(MeasuringUnits());
    SortWindows(CompareLayerDepth, &IObject::GetLayerDepth, false, m_layerDepthSort);

    auto vi = m_vecUI.begin();
    for (; vi != m_vecUI.end(); vi++)
    {
        if ((*vi)->IsEnabled())
        {
            const bool result = (*vi)->Update();
            if (false == result)
            {
                return false; //. stop calling Update functions
            }
        }
    }

    return true;
}

bool mu::ui::window::CManager::Render()
{
    const UI::Scaling::ScopedActiveTransform units(MeasuringUnits());
    SortWindows(CompareLayerDepth, &IObject::GetLayerDepth, false, m_layerDepthSort);
    // A copy kept as a member, see UpdateMouseEvent().
    auto& vecUI = m_vecRenderScratch;
    vecUI.assign(m_vecUI.begin(), m_vecUI.end());

    for (CObject* object : vecUI)
    {
        if (!object->IsVisible())
            continue;
        object->PrepareFrame();
    }

    auto vi = vecUI.begin();
    for (; vi != vecUI.end(); vi++)
    {
        if ((*vi)->IsVisible())
        {
            (*vi)->Render();
        }
    }

    return true;
}

CObject* mu::ui::window::CManager::GetActiveMouseUIObj()
{
    return m_pActiveMouseUIObj;
}

CObject* mu::ui::window::CManager::GetActiveKeyUIObj()
{
    return m_pActiveKeyUIObj;
}

void mu::ui::window::CManager::ResetActiveUIObj()
{
    m_pActiveMouseUIObj = NULL;
    m_pActiveKeyUIObj = NULL;
}

bool mu::ui::window::CManager::IsPointerOnOtherWindow(const CObject* pUIObj) const
{
    return m_pActiveMouseUIObj != nullptr && m_pActiveMouseUIObj != pUIObj && m_pActiveMouseUIObj->IsPointerOnWindow();
}

bool mu::ui::window::CManager::IsPointerOnWindowUnder(CObject* pUIObj) const
{
    const float depth = pUIObj->GetLayerDepth();
    for (CObject* other : m_vecUI)
    {
        if (other == pUIObj || !other->IsVisible() || other->GetLayerDepth() >= depth)
            continue;
        Rml::ElementDocument* document = other->GetPlacedDocument();
        if (document != nullptr && UI::RmlBridge::IsPointerWithin(document->GetElementById(other->PlacedRootId())))
            return true;
    }
    return false;
}

bool mu::ui::window::CManager::IsPointOnWindow(float x, float y) const
{
    for (CObject* window : m_vecUI)
    {
        if (!window->IsVisible())
            continue;
        Rml::ElementDocument* document = window->GetPlacedDocument();
        if (document != nullptr && UI::RmlBridge::IsPointWithin(document->GetElementById(window->PlacedRootId()), {x, y}))
            return true;
    }
    return false;
}

bool mu::ui::window::CManager::IsInterfaceVisible(DWORD dwKey)
{
    CObject* pObj = FindUIObj(dwKey);
    if (NULL == pObj)
    {
        return false;
    }
    return pObj->IsVisible();
}

bool mu::ui::window::CManager::IsInterfaceEnabled(DWORD dwKey)
{
    CObject* pObj = FindUIObj(dwKey);
    if (NULL == pObj)
        return false;
    return pObj->IsEnabled();
}

void mu::ui::window::CManager::ShowInterface(DWORD dwKey, bool bShow /* = true*/)
{
    CObject* pObj = FindUIObj(dwKey);
    if (NULL != pObj)
        pObj->Show(bShow);
}

void mu::ui::window::CManager::EnableInterface(DWORD dwKey, bool bEnable /* = true*/)
{
    CObject* pObj = FindUIObj(dwKey);
    if (NULL != pObj)
        pObj->Enable(bEnable);
}

void mu::ui::window::CManager::ShowAllInterfaces(bool bShow /* = true*/)
{
    auto mi = m_mapUI.begin();
    for (; mi != m_mapUI.end(); mi++)
        (*mi).second->Show(bShow);
}

void mu::ui::window::CManager::EnableAllInterfaces(bool bEnable /* = true*/)
{
    auto mi = m_mapUI.begin();
    for (; mi != m_mapUI.end(); mi++)
        (*mi).second->Show(bEnable);
}

bool mu::ui::window::CManager::CompareLayerDepth(IObject* pObj1, IObject* pObj2)
{
    return pObj1->GetLayerDepth() < pObj2->GetLayerDepth();
}

bool mu::ui::window::CManager::CompareLayerDepthReverse(IObject* pObj1, IObject* pObj2)
{
    return pObj1->GetLayerDepth() > pObj2->GetLayerDepth();
}

bool mu::ui::window::CManager::CompareKeyEventOrder(IObject* pObj1, IObject* pObj2)
{
    return pObj1->GetKeyEventOrder() > pObj2->GetKeyEventOrder();
}

