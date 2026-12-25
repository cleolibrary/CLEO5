#pragma once

#include "../cleo_sdk/CLEO.h"
#include "../cleo_sdk/CLEO_Utils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace CLEO
{
    // Owns callback registration, lookup and dispatch.
    // https://github.com/cleolibrary/CLEO5/wiki/Callback-System
    class CCallbackManager
    {
      public:
        static constexpr std::size_t CallbackCount = 26;

        void Add(DWORD id, void* func)
        {
            if (!IsValid(id))
            {
                TRACE("Invalid callback id: %d", (int)id);
                return;
            }
            if (func == nullptr)
            {
                TRACE("Attempted to register null callback for id %d", (int)id);
                return;
            }

            StageOrApply(true, id, func);
        }

        void Remove(DWORD id, void* func)
        {
            if (!IsValid(id))
            {
                TRACE("Invalid callback id: %d", (int)id);
                return;
            }
            if (func == nullptr)
            {
                TRACE("Attempted to unregister null callback for id %d", (int)id);
                return;
            }

            StageOrApply(false, id, func);
        }

        bool Has(DWORD id) const { return IsValid(id) && m_hasCallbacks[Index(id)]; }

        // Listener-only event: all listeners are invoked in registration order; return values ignored.
        template <typename... Args> void Call(eListenerId id, Args... args)
        {
            const DWORD listenerId = static_cast<DWORD>(id);
            if (IsEventActive(listenerId)) return; // suppress re-entrant same-event dispatch
            if (!Has(listenerId)) return;

            DispatchScope scope(*this, listenerId);
            InvokeListeners(listenerId, args...);
        }

        // Before* handler event: listeners run first, then the handler chain stops at the first claim.
        // After* handler events use the specialized overload below.
        template <typename R, R Default, typename... Args> R Call(eHandlerId id, Args... args)
        {
            const DWORD handlerId  = static_cast<DWORD>(id);
            const DWORD listenerId = PairedListenerId(id);

            if (IsEventActive(listenerId)) return Default; // suppress re-entrant same-event dispatch
            if (!Has(handlerId) && !Has(listenerId)) return Default;

            DispatchScope scope(*this, listenerId);
            InvokeListeners(listenerId, args...);
            return InvokeHandlers<R, Default>(handlerId, args...);
        }

        // AfterOpcodeExecuted: handlers run first and determine the final result;
        // listeners then observe that final result.
        template <typename R, R Default>
        R Call(eHandlerId id, CRunningScript* pScript, DWORD opcode, OpcodeResult result)
        {
            const DWORD handlerId  = static_cast<DWORD>(id);
            const DWORD listenerId = PairedListenerId(id);

            if (IsEventActive(listenerId)) return Default; // suppress re-entrant same-event dispatch
            if (!Has(handlerId) && !Has(listenerId)) return Default;

            DispatchScope scope(*this, listenerId);

            const R handled     = InvokeHandlers<R, Default>(handlerId, pScript, opcode, result);
            const R finalResult = (handled != Default) ? handled : static_cast<R>(result);
            InvokeListeners(listenerId, pScript, opcode, finalResult);
            return handled;
        }

      private:
        struct PendingOp
        {
            bool add;
            DWORD id;
            void* func;
        };

        struct DispatchScope
        {
            explicit DispatchScope(CCallbackManager& manager, DWORD eventId);
            ~DispatchScope();

            CCallbackManager& m_manager;
            DWORD m_eventId;
        };

        static constexpr bool IsValid(DWORD id) { return static_cast<std::size_t>(id) < CallbackCount; }

        static constexpr std::size_t Index(DWORD id) { return static_cast<std::size_t>(id); }

        bool IsEventActive(DWORD eventId) const { return m_activeEvents[Index(eventId)] > 0; }

        static constexpr DWORD PairedListenerId(eHandlerId id)
        {
            switch (id)
            {
            case eHandlerId::BeforeScriptProcessed:
                return static_cast<DWORD>(eListenerId::BeforeScriptProcessed);
            case eHandlerId::BeforeOpcodeExecuted:
                return static_cast<DWORD>(eListenerId::BeforeOpcodeExecuted);
            case eHandlerId::AfterOpcodeExecuted:
                return static_cast<DWORD>(eListenerId::AfterOpcodeExecuted);
            case eHandlerId::BeforeOpcodeStringParamRead:
                return static_cast<DWORD>(eListenerId::BeforeOpcodeStringParamRead);
            case eHandlerId::BeforeErrorShown:
                return static_cast<DWORD>(eListenerId::BeforeErrorShown);
            default:
                return 0;
            }
        }

        template <typename... Args> void InvokeListeners(DWORD id, Args... args)
        {
            if (!Has(id)) return;

            typedef void WINAPI callback(Args...);
            for (void* func : m_callbacks[Index(id)])
            {
                ((callback*)func)(args...);
            }
        }

        template <typename R, R Default, typename... Args> R InvokeHandlers(DWORD id, Args... args)
        {
            if (!Has(id)) return Default;

            typedef R WINAPI callback(Args...);
            for (void* func : m_callbacks[Index(id)])
            {
                R result = ((callback*)func)(args...);
                if (result != Default) return result;
            }
            return Default;
        }

        void StageOrApply(bool add, DWORD id, void* func)
        {
            // Preserve ordering with already staged operations, and never mutate
            // a list that dispatch may currently be iterating.
            if (m_dispatchDepth > 0 || !m_pending.empty())
            {
                m_pending.push_back({add, id, func});
                return;
            }

            if (add)
                ApplyAdd(id, func);
            else
                ApplyRemove(id, func);
        }

        void ApplyPending()
        {
            if (m_pending.empty()) return;

            std::vector<PendingOp> pending;
            pending.swap(m_pending);

            for (const PendingOp& op : pending)
            {
                if (op.add)
                    ApplyAdd(op.id, op.func);
                else
                    ApplyRemove(op.id, op.func);
            }
        }

        void ApplyAdd(DWORD id, void* func)
        {
            const auto idx = Index(id);
            auto& list     = m_callbacks[idx];
            if (std::find(list.begin(), list.end(), func) == list.end())
            {
                list.push_back(func);
                m_hasCallbacks[idx] = true;
            }
        }

        void ApplyRemove(DWORD id, void* func)
        {
            const auto idx = Index(id);
            auto& list     = m_callbacks[idx];
            auto it        = std::find(list.begin(), list.end(), func);
            if (it != list.end())
            {
                list.erase(it);
            }
            m_hasCallbacks[idx] = !list.empty();
        }

        std::array<std::vector<void*>, CallbackCount> m_callbacks;
        std::array<bool, CallbackCount> m_hasCallbacks{};
        std::array<int, CallbackCount> m_activeEvents{};
        std::vector<PendingOp> m_pending;
        int m_dispatchDepth = 0;
    };

    inline CCallbackManager::DispatchScope::DispatchScope(CCallbackManager& manager, DWORD eventId)
        : m_manager(manager), m_eventId(eventId)
    {
        ++m_manager.m_dispatchDepth;
        ++m_manager.m_activeEvents[Index(eventId)];
    }

    inline CCallbackManager::DispatchScope::~DispatchScope()
    {
        --m_manager.m_activeEvents[Index(m_eventId)];
        if (--m_manager.m_dispatchDepth == 0)
        {
            m_manager.ApplyPending();
        }
    }
} // namespace CLEO
