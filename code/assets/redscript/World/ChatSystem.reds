module CyberpunkMP.World

// import Codeware.* -- REMOVED 2026-12-27: module Codeware is EMPTY (Codeware.reds is
// two lines, just "module Codeware"), so this resolved to nothing. REDscript 1.0 calls that
// UNRESOLVED_IMPORT where 0.5 tolerated it. What we actually use from Codeware are the native
// engine declarations in Codeware.Global.reds, which carry NO module and need no import.
import CyberpunkMP.*

public native class ChatSystem extends IScriptable {
    public native func Send(message: String);
    public native func GetUsername() -> String;
    // Persist the trade overlay placement (x/y fraction, zoom, gap) to a file so it survives
    // relaunch. LoadTradePlacement returns (0,0,0,0) when nothing is saved.
    public native func SaveTradePlacement(x: Float, y: Float, zoom: Float, gap: Float) -> Void;
    public native func LoadTradePlacement() -> Vector4;

    public func HandleChatMessage(author: String, message: String) {
        let evt: ref<ChatMessageUIEvent>;
        evt.author = author;
        evt.message = message;

        LogChannel(n"DEBUG", s"[ChatSystem] HandleChatMessage: " + message);
        let uiSystem = GameInstance.GetUISystem(GetGameInstance());        
        uiSystem.QueueEvent(evt);
    }
    // private final func OnConnectToServer(request: ref<ConnectToServerRequest>) -> Void {
        // this.m_Blackboard.SetBool(GetAllBlackboardDefs().UI_ComDevice.ContactsActive, open, true);
    // }
}
