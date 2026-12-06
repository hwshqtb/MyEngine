#ifndef HWSHQTB__UI__WIDGET_T_H
#define HWSHQTB__UI__WIDGET_T_H

/// @file widget_t.h
/// @brief widget_t: the visual control shared by the retained and the immediate host.

#include <cstddef>

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/gui/ray_t.h"
#include "hwshqtb/metaobject/object_t.h"
#include "hwshqtb/ui/export.h"
#include "hwshqtb/ui/item2d_t.h"

namespace hwshqtb::gui {
    class painter_t;
}

namespace hwshqtb::ui {
    class layout_t;
    class scroll_view_t;

    /// @brief A visual control: an item with a filtered view of the object tree, interaction,
    ///        properties and a layout (the QWidget subset W1-W3 needs).
    ///
    /// @par One tree, two views
    /// A widget IS an item_t and an object_t: ownership and lifetime stay entirely with the object
    /// tree (a widget's destructor detaches it from its parent, and a parent deletes its children).
    /// Visual traversal — rendering, hit testing, layout, z-order — only looks at the children whose
    /// object_t::is_item() is true, so a widget may own plain object_t children (a controller, a
    /// model, a timer) without them ever being arranged, rendered or hit-tested. The reflected
    /// visible/enabled properties and their signals belong to item_t, because every visual node has
    /// that state. Hover and focus are WIDGET state (see the presentation-state note below), while
    /// the focus CHAIN is item-level, so a widget and an immediate host are peers in the world's Tab
    /// chain. is_widget() is narrowed to "is a ui::widget_t" (parent_widget(), type checks).
    ///
    /// @par Presentation state: hover and focus
    /// The two states a control paints but that are NOT session facts of its own:
    ///  - hover is a 2D control's PRESENTATION state. Its criterion is the device-plane rectangle,
    ///    and only a visible control needs it (a hover border or background), so it belongs to
    ///    widget_t: an item that is not a widget has no pixels to show it.
    ///  - focus here is the VISUAL COPY of the session focus on a control (the focus ring). The
    ///    session authority (the ui::world_t at the root of the item chain) holds the focus cursor and
    ///    is the truth; the widget copy only exists for painting. The authority writes it by
    ///    DISPATCHING a focused_event_t, never by calling a setter.
    /// A non-widget item can still be a focus STATION (ui::im_host_t is an item2d_t, not a
    /// widget_t): it only REACTS to focused_event_t (losing the outer focus clears its inner one)
    /// and stores no flag, which is why the focused_event() hook stays on item_t and only the state
    /// moved here.
    ///
    /// @par The two write ends of `focused`
    ///  1. the public set_focused(bool) inherited from item_t is a COMMAND: it walks to the nearest
    ///     ui::world_t and asks it to move the focus. The reflected `focused` property therefore
    ///     writes through the same command — write("focused", true) has no back door around the
    ///     authority;
    ///  2. the private apply_focused(bool) is the STATE write: only the focused_event() handler calls
    ///     it, so the visible copy changes exactly when the authority says so.
    /// The hover state follows the same split in a simpler shape: the authority dispatches a
    /// hovered_event_t, and the handler writes the state through set_hovered().
    /// Both state writes follow the project order — state, then signal, then the repaint request.
    ///
    /// @par Geometry
    /// geometry is relative to the parent item (the top-left corner is the offset the parent's paint
    /// translates by). rect(), map_to_global() and map_from_global() come from item2d_t and accumulate
    /// the whole item ancestor chain, so a point can be moved between any two levels of the tree.
    ///
    /// @par Host neutrality
    /// The input hooks take the two event payloads (gui::pointer_t / gui::input_t), never a window,
    /// and a paint pass carries a painter_t, never a window. update() only ASKS for a repaint: a world
    /// installs the sink (widget_world_t installs one on the root that publishes the tree's damage and
    /// paints the frame) and decides when the frame is painted. repaint() asks through the same sink
    /// with the request SENT, so the host paints it before the call returns. The same two functions
    /// therefore serve the retained world and the immediate host.
    ///
    /// @par Control contract
    /// A concrete control of this layer (a widget_t subclass with reflected properties) follows five
    /// rules, and every control shipped here is written against them:
    ///  1. Its property_trait_flag::USER property is the value the immediate host's control() returns
    ///     for that class. A control declares at most one.
    ///  2. A control whose USER property is WRITABLE has persistent state, with a setter (set_checked,
    ///     set_value, set_text, ...) that the host's state store restores through. The caller may also
    ///     keep the value itself and feed it in every frame, so the control never owns the only copy.
    ///  3. A READ-ONLY USER property is a command result (push_button_t's clicked): control() returns
    ///     it for the frame that produced it, but it has no setter, so it is not state and is never
    ///     snapshotted.
    ///  4. A setter announces a real change with the property's notifier signal, when — and only
    ///     when — the value actually changes: set_checked() emits checked_changed(), set_value() emits
    ///     value_changed(), set_text() emits text_changed(). The control's own action writes through
    ///     the same setter, so an interaction and an external write are announced by the same signal;
    ///     there is no separate per-frame event bit.
    ///  5. A control is therefore drivable without frame-to-frame identity: its persistent state is
    ///     the writable USER property, which the host carries across passes, so a host may delete a
    ///     control and create a fresh one under the same name at any pass boundary and the same
    ///     driving code keeps working.
    ///
    /// @par Keyboard
    /// A focusable control handles keys in its OWN input_event(): it consumes only the keys it recognises
    /// (Space and Return activate a push button, Space toggles a check box) and returns false for
    /// every other key and for every key step without the focus. Navigation stays outside the control:
    /// Tab, the focus chain and the focus policy belong to the world or the immediate host, which are
    /// the focus authority. The rule is host-neutral — the retained world delivers a key step to the
    /// focused item, ui::im_host_t delivers it to its focused control, and both call the same
    /// input_event(), so one control implementation serves both hosts.
    ///
    /// @par Painting
    /// Painting is event dispatch: a paint_event_t reaches a widget through event(), whose PAINT
    /// branch runs paint_event() (this widget's own pixels) and then paint_item_children() (each item
    /// child gets its own prepared paint event). Every level clips to its own rectangle, so a child
    /// that sticks out of its parent is clipped away. A child can be clipped further by the container:
    /// items_rect() is the rectangle a child is both PAINTED and HIT in, so the two sides of the same
    /// question can never answer differently. An invisible widget is skipped together with its whole
    /// subtree.
    ///
    /// @par Partial repaint and occlusion
    /// A frame paints the damaged rectangles of the window, so the dispatch first narrows the pass to
    /// the painter's clip and returns without painting when this widget's rectangle does not intersect
    /// it: an item the frame never reaches keeps its damage for the frame that does. Among the
    /// children, one that is completely covered by an OPAQUE sibling above it (item2d_t::opaque())
    /// is not painted at all, and a partly covered one is painted clipped to its visible part — the
    /// same pixels a full frame would leave there, without the work.
    ///
    /// @par Parents
    /// The constructor's parent must be a widget (that is the visual parent). object_t::set_parent()
    /// stays available unchanged: attaching a widget under a NON-item object is safe but makes it a
    /// visual root — it is not arranged, painted or hit-tested by any widget traversal, parent_widget()
    /// answers nullptr and map_to_global() stops there, because a non-item object has no coordinate
    /// system to contribute. Use the widget constructor (or set the parent on a widget) for normal
    /// trees.
    ///
    /// @par Layout
    /// A widget may own one layout_t (set_layout() takes ownership). The layout arranges the widget's
    /// ITEM children; it is re-applied whenever the widget's rectangle really changes (so a resize
    /// lays the children out again) and whenever an item child is added to or removed from this
    /// widget. relayout() runs it on demand; a widget without a layout ignores all of this and keeps
    /// manual child geometry.
    /// The layout also answers the CONTAINER's natural size (layout_t::size_hint()) and its floor
    /// (layout_t::minimum_size()), so a widget with a layout asks for what its children need; without
    /// one it has no size opinion of its own.
    /// The size hint / minimum hint accessors below (together with item2d_t's policy and stretch) are
    /// what the layouts consult.
    ///
    /// @par Reflected state
    /// geometry IS a reflected property (item2d_t's `geometry`): rect_t is a canonical type, so the
    /// reflection surface carries it like any other value. The item hierarchy's annotated state
    /// properties are visible / enabled (on item_t) plus hovered / focused (on the widget, see the
    /// presentation-state note), all found on a widget through the meta-object chain.
    class HWSHQTB_UI_EXPORT widget_t : public item2d_t {
        OBJECT

    public:
        /// @brief Construct a widget, optionally parented to another widget.
        /// @param parent The visual parent; nullptr makes this a root widget. The parent owns this
        ///        widget (the object tree deletes it).
        explicit widget_t(widget_t* parent = nullptr);

        /// @brief Detach from the parent (done by ~object_t) and destroy the whole widget subtree.
        ~widget_t() override;

        widget_t(const widget_t&) = delete;
        widget_t& operator=(const widget_t&) = delete;
        widget_t(widget_t&&) = delete;
        widget_t& operator=(widget_t&&) = delete;

        /// @name Presentation state (see the class note)
        /// @{
        /// @brief Whether the pointer is currently over this widget.
        /// @note The `hovered` property: written by set_hovered(), announced by hovered_changed().
        /// @note This is a 2D control's presentation state, so it lives on the widget and not on the
        ///       item: only a widget has pixels to show it.
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("hovered", "set_hovered", "hovered_changed")]]
        bool hovered() const noexcept;

        /// @brief Record the hover state: state, then the signal, then the repaint request.
        /// @param hovered The new state. true is refused for a widget that is disabled or not
        ///        visible in the window, so such a widget never enters hover.
        /// @note This is the STATE write. The authority dispatches a hovered_event_t instead of
        ///       calling it directly; the default hovered_event() handler routes the event here.
        /// @note Only a real change emits the signal and requests the repaint.
        void set_hovered(bool hovered);

        /// @brief Whether this widget holds the keyboard focus (the visual copy the focus ring
        ///        paints).
        /// @note The `focused` property: written through the inherited item_t::set_focused() command,
        ///       announced by focused_changed(); the private apply_focused() is the only writer of the
        ///       flag (the focused_event() handler calls it), so this is exactly the authority's view,
        ///       mirrored for painting.
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("focused", "set_focused", "focused_changed")]]
        bool focused() const noexcept;
        /// @}

        /// @brief The top-left corner in parent-relative coordinates (geometry().top_left()).
        ::hwshqtb::gui::point_t pos() const;

        /// @brief The widget extent (geometry()'s width/height).
        ::hwshqtb::gui::extent_t size() const;

        /// @brief The natural size this widget asks for (Qt's sizeHint) — its OPINION.
        /// @return The installed layout's size_hint() when there is one, otherwise {0, 0}: a widget
        ///         with neither content nor a layout has no opinion and a layout will collapse it.
        /// @note A layout does NOT ask this directly: it asks item2d_t::effective_size_hint(), which
        ///       applies the fixed constraint and clamps the opinion to minimum_size_hint(). A
        ///       content-derived control overrides THIS and never needs to know about constraints.
        /// @note Deliberately not size(): a hint that follows the current geometry would be circular
        ///       (the layout uses the hint to set the geometry that would then be the hint).
        ::hwshqtb::gui::extent_t size_hint() const override;

        /// @brief The smallest size a layout may shrink this widget to (Qt's minimumSizeHint).
        /// @return The installed layout's minimum_size() when there is one, otherwise {0, 0}.
        /// @note Virtual: a control with a content-derived minimum overrides this. A shrinking layout
        ///       stops at it, and only the overfull rule (which cuts the biggest item first) can go
        ///       below it when even the minimums do not fit the available space.
        /// @note A container answers the floor its children impose through this; it is what makes a
        ///       child's minimum_size() reach the ancestors' floors.
        ::hwshqtb::gui::extent_t minimum_size_hint() const override;

        /// @brief The installed layout, or nullptr.
        layout_t* layout() const;

        /// @brief Install (or clear) the layout of this widget's item children.
        /// @param layout The new layout; this widget takes ownership and deletes the previously
        ///        installed one. nullptr removes the layout and leaves child geometry alone.
        /// @note A newly installed layout is applied immediately. Passing the same pointer again is a
        ///       no-op (the ownership transfer would otherwise delete the object being installed).
        void set_layout(layout_t* layout);

        /// @brief Apply the installed layout to this widget's client rect (no-op without a layout).
        /// @note Called automatically by geometry_event() (a real rectangle change) and by
        ///       child_added()/child_removed(). Each placed child receives its rectangle through
        ///       set_geometry(), so it is repainted.
        /// @note Virtual: a container whose content area is INSET inside its rectangle (group_box_t
        ///       reserves a title strip) overrides it to apply the layout to the content area; every
        ///       automatic relayout call above dispatches to the override.
        virtual void relayout();

        /// @brief The visual parent widget, or nullptr for a root widget.
        /// @note Answers nullptr when the object-level parent is not a widget (see the class note on
        ///       parents).
        widget_t* parent_widget() const;

        /// @brief Request a repaint of the whole widget (QWidget::update()).
        ///
        /// Records the damage through unite_damage() (this widget and every widget ancestor) and
        /// then POSTS an update_request_event_t (QEvent::UpdateRequest) through the request channel at
        /// low priority; a tree without a host only records the damage. widget_world_t receives the
        /// request, publishes the tree's damage as the window's pending damage and paints the frame, so
        /// a repaint from any nested widget is COALESCED with every other one into the next frame.
        void update();

        /// @brief Paint the whole widget NOW (QWidget::repaint()).
        ///
        /// Same damage record and same update_request_event_t as update(): the pixels painted are
        /// exactly this widget's rectangle, and no other request type is involved. Only the DELIVERY
        /// differs — the request is SENT to the host instead of posted, so the host handles it (publishes
        /// the damage and paints the frame) before this returns. Use it when the caller needs the pixels
        /// to be current at the end of the call (a synchronous capture, a test that drives frames itself);
        /// ordinary redraws go through update(), which coalesces.
        /// @note Repainting from INSIDE a paint pass is not allowed, exactly like Qt: the frame is
        ///       already running and would be re-entered.
        void repaint();

        /// @brief Request a repaint of @p local (QWidget::update(rect)).
        /// @param local The damaged rectangle in THIS widget's coordinates; it is mapped to window
        ///        coordinates and recorded on the widget and every widget ancestor.
        /// @note The damage record alone does not schedule a frame: like update(), this form also
        ///       asks the host for a frame through the request channel, so the host paints it.
        void update(::hwshqtb::gui::rect_t local);

        /// @brief The damage recorded on this widget's subtree, in window coordinates.
        /// @return The region; empty when nothing was recorded or the paint path cleared it. The view is
        ///         invalidated by the next update() / clear_damage() of this widget.
        /// @note Damage belongs to the WIDGET layer: an item_t that is not a widget has no pixels and
        ///       therefore no repaint record.
        const ::hwshqtb::gui::region_t& damage() const noexcept;

        /// @brief Drop the recorded damage (called by the paint path once the widget has been painted).
        /// @note A widget whose paint is not reached by a frame (a hidden subtree) keeps its damage:
        ///       "not painted" must stay visible to the next partial repaint.
        /// @note noexcept.
        void clear_damage() noexcept;

        /// @brief Move the part of this widget's damage record inside @p local by (@p dx, @p dy).
        /// @param local The shifted rectangle in THIS widget's coordinates (the form update() takes).
        /// @param dx The horizontal shift: a recorded pixel at x() ends up at x() + @p dx.
        /// @param dy The vertical shift: a recorded pixel at y() ends up at y() + @p dy.
        /// @note Damage describes pixels, so when those pixels move, their damage has to move with
        ///       them; what leaves the rectangle is dropped. The scroll fast path calls this on the ROOT
        ///       with the same rectangle it hands the host, so the tree's record and the host's pending
        ///       damage keep describing the same region.
        void translate_damage(::hwshqtb::gui::rect_t local, int dx, int dy);

        /// @brief Unite @p local (this widget's coordinates) into this widget and every WIDGET ancestor.
        /// @param local The damaged rectangle; empty is ignored.
        /// @note A non-widget item ancestor has no damage record, so the walk only unites where a record
        ///       exists — that is what keeps the record on the layer that can render.
        void unite_damage(::hwshqtb::gui::rect_t local);

        /// @brief Whether this object is a visual widget; always true for widget_t.
        /// @note The core-layer contract: is_widget() == true implies a widget_t, so the widget layer
        ///       may static_cast after this check.
        /// @note Hidden from the meta-info, like the base declaration: not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        bool is_widget() const noexcept override {
            return true;
        }

        /// @brief Re-lay out @p child after it was attached to this widget.
        /// @param child The newly attached child (never nullptr in the notification).
        /// @note The override chains to item_t::child_added(), which stamps the adopted subtree with
        ///       this widget's world; the widget layer's own use is that an item child re-runs the
        ///       layout.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API. A reflected
        ///       virtual would add an entry to widget_t's table (and its subclasses' counts).
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void child_added(::hwshqtb::metaobject::object_t* child) override;

        /// @brief Re-lay out the remaining children after @p child was detached.
        /// @param child The detached child.
        /// @note The notification runs from the child's destructor too, where the dynamic type is
        ///       already object_t (so is_widget() would answer false for a dying widget); the
        ///       override therefore re-lays out unconditionally. A plain object_t child triggers one
        ///       harmless extra pass.
        /// @note The override chains to item_t::child_removed(), which clears the world pointer of
        ///       the released subtree; there too a child that is already object_t is skipped.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void child_removed(::hwshqtb::metaobject::object_t* child) override;

        /// @brief Event entry point: dispatch the paint pass and the 2D state events.
        /// @param event The event; nullptr answers false.
        /// @return true when the event was handled; otherwise item2d_t::event()'s answer.
        /// @note A PAINT event is the framework pass: paint_event() draws this widget's OWN pixels
        ///       (the virtual the controls override), paint_item_children() then hands every item
        ///       child its own prepared paint event, and clear_damage() finishes the pass.
        /// @note A UI_HOVERED event is dispatched here (this layer owns the hover state and its
        ///       virtual handler, which item_t deliberately does not have); a UI_FOCUSED event
        ///       falls through to item_t::event(), whose focused_event() hook widget_t overrides, so
        ///       there is exactly ONE dispatch for each.
        /// @note The PAINT branch requires the painter to be already translated to this widget and
        ///       clipped to rect(), and the damage to be in this widget's coordinates: the parent's
        ///       dispatch (paint_tree() for a root, widget_t::send_paint() for a child) did that
        ///       before the event was sent.
        /// @note Every other type falls through to item2d_t::event() unchanged, which is what keeps
        ///       the 2D state events and the item/core handlers working.
        bool event(::hwshqtb::metaobject::event_t* event) override;

        /// @brief Emitted when set_hovered() actually changes the hover state.
        /// @param hovered The new state.
        SIGNAL(void hovered_changed(bool hovered) const)

        /// @brief Emitted when the focus authority's focused_event() actually changes the visual
        ///        focus copy.
        /// @param focused The new state.
        SIGNAL(void focused_changed(bool focused) const)

        /// @brief The deepest visible, enabled item child hit by @p ray.
        ///
        /// Children are searched in REVERSE order, so the one added last (painted last, i.e. on top)
        /// wins where two overlap. Invisible and disabled items are skipped together with their
        /// subtrees. A point inside this widget but outside every child yields nullptr, i.e. the hit
        /// is this widget itself.
        ///
        /// A child only owns the points inside items_rect(child) ∩ child->geometry(): a child that a
        /// container clips is NOT hit where it is clipped away, which is what keeps a scrolled content
        /// from stealing the presses meant for the scroll bars beside the viewport.
        ///
        /// @param ray The picking ray, in THIS widget's coordinates.
        /// @return The hit item, or nullptr.
        item2d_t* hit(const ::hwshqtb::gui::ray_t& ray) const override;

    protected:
        /// @brief Draw THIS widget's own pixels for one pass (QWidget::paintEvent).
        /// @param event The pass. event->painter() is already translated to this widget's origin and
        ///        clipped to its rect(), and event->damage() is in this widget's own coordinates — the
        ///        PAINT branch of event() did that before calling here.
        /// @note Own pixels ONLY: the item children are painted by the framework after this returns, so an
        ///       override never has to call the base to keep the subtree visible.
        /// @note A container that paints decoration (a group box's frame, a viewport's border) overrides
        ///       this and draws; it does not traverse.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void paint_event(paint_event_t* event);
        /// @brief React to this widget's hover state having changed: write the state, announce it and
        ///        request the repaint.
        /// @param event The event; event->hovered() is the new state.
        /// @note This is the widget's EXTENSION POINT for hover feedback. The default routes the
        ///       event into set_hovered() (state, signal, repaint); a row view overrides it to also
        ///       damage only the rows the pointer left and entered, and calls this base to keep the
        ///       state write.
        /// @note This hook lives on widget_t (not item_t): hover is a 2D control's presentation
        ///       state, so an item that is not a widget never receives it.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void hovered_event(hovered_event_t* event);

        /// @brief React to this widget having gained or lost the focus: write the visual copy, then
        ///        request the repaint.
        /// @param event The focus event; event->has_focus() is the new state.
        /// @note This belongs to the WIDGET layer: the state and its repaint are what a focus ring
        ///       needs, while item_t's default handler is deliberately empty (a non-widget focus
        ///       station only reacts). The handler calls the private apply_focused(), the ONE state
        ///       write; an override that wants the state written and the repaint requested must call
        ///       widget_t::focused_event().
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void focused_event(focused_event_t* event) override;

        /// @brief React to the widget rectangle having really changed: lay the children out again and
        ///        ask for the frame.
        /// @param event The geometry event; the new rectangle is already stored on the item.
        /// @note item2d_t::set_geometry() stored the new rectangle already; this layer adds the two
        ///       reactions a widget owns: re-applying its own layout (the children then ask for their
        ///       own repaints through their set_geometry()) and reaching the host's frame sink through
        ///       widget_t::update() (item_t::notify_repaint() is the plain item hook and does nothing).
        /// @note Hidden from the meta-info for the same reason as focused_event().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void geometry_event(geometry_event_t* event) override;

        /// @brief Paint the item children of this widget (bottom to top), culling what the opaque ones
        ///        above already cover.
        ///
        /// Children are painted in child order — the last one added is painted last, i.e. on top — and a
        /// child is only painted over the part of its rectangle that no opaque sibling ABOVE it covers
        /// AND that lies inside items_rect(child) (the container's clip, the same rectangle hit() uses).
        /// A child left with no damage is skipped, so it receives no paint event at all (Qt's
        /// WA_OpaquePaintEvent culling). The painter must already be translated to this widget and
        /// clipped to its rect(), which the PAINT branch of event() guarantees.
        ///
        /// @param painter The painter of the current frame.
        /// @param damage The part of this widget's rectangle the frame paints, in this widget's
        ///        coordinates. The occlusion rule subtracts an opaque child's area from it, and every
        ///        child receives its own remainder as paint_event_t::damage().
        /// @param skip An item child to leave out (a container that painted it separately, such as the
        ///        content of a scroll area); nullptr paints every item child.
        /// @note Painting is one pass per visible damage rectangle, because the ui layer owns no pass
        ///       policy: it asks the painter for one clip per rectangle and dispatches there.
        /// @note The PAINT branch of event() runs this traversal after paint_event(), so the occlusion
        ///       rule has exactly one implementation and a container that overrides paint_event() only
        ///       has to draw its own decoration there.
        void paint_item_children(::hwshqtb::gui::painter_t& painter,
                                 const ::hwshqtb::gui::region_t& damage,
                                 const item_t* skip = nullptr);

        /// @brief The item child this widget paints ITSELF during paint_event(), so the framework skips it.
        /// @return nullptr (the default) to let the traversal paint every item child.
        /// @note A container that paints one child through its own translation (a viewport's content, which
        ///       is mapped through source_rect() -> destination_rect()) answers that child here; painting it
        ///       again as an ordinary child would draw it twice, the second time without the translation.
        virtual const item_t* paint_skip() const noexcept;

        /// @brief Ask the nearest widget on the parent chain that installed a scroll sink to shift
        ///        already-painted pixels.
        /// @param local The scrolled rectangle in THIS widget's coordinates.
        /// @param dx The horizontal shift of the painted content, in pixels.
        /// @param dy The vertical shift of the painted content, in pixels.
        /// @note Without a sink the container damages the whole rectangle instead, which is the correct
        ///       but slow path.
        /// @note Protected, not public: a subclass container uses it to request a pixel shift instead
        ///       of repainting the whole area (受保护：子类容器用它请求像素位移，而不是整块重绘).
        void notify_scroll(::hwshqtb::gui::rect_t local, int dx, int dy);

    private:
        /// @brief This widget's state changed: record the damage and ask the host for a frame.
        /// @note The item layer calls this from every setter that changes something visible; an item that
        ///       is not a widget leaves it as the empty default, because it has no pixels to repaint.
        /// @note This is the override of item_t::notify_repaint(), and it is what makes "a setter asks for
        ///       a repaint" reach the host in a widget tree.
        void notify_repaint() override;

        /// @brief Prepare @p painter for one item child and send it the paint event of @p visible.
        /// @param child The item child to paint.
        /// @param painter The painter of the pass, already translated to THIS widget and clipped to
        ///        its rect(); the pass's damage is in this widget's coordinates.
        /// @param visible The part of the child this pass paints, in this widget's coordinates (its
        ///        rectangle narrowed by the frame's damage and by the opaque siblings above it).
        /// @note The one place the child coordinate change lives: save, clip, translate to the child's
        ///       origin, convert the damage into the child's coordinates, dispatch, restore. A
        ///       container that paints a child itself (a viewport's content) goes through
        ///       paint_tree() around its own mapping instead.
        void send_paint(item2d_t& child, ::hwshqtb::gui::painter_t& painter,
                        const ::hwshqtb::gui::region_t& visible);

        /// @brief Ask the host for a frame on the request channel, without recording any damage.
        void request_frame();

        /// @brief Move the widget to @p rect without recording damage.
        /// @param rect The new geometry in the parent's coordinates.
        /// @note For a container that has already accounted for the pixels: a scrolled child moves over
        ///       the shifted pixels, so damaging its whole rectangle again would repaint the entire
        ///       viewport on every scroll step and defeat the scroll fast path.
        /// @note Private and reachable only through member functions of this class or the scroll
        ///       container: a general caller must go through set_geometry().
        void set_geometry_silently(::hwshqtb::gui::rect_t rect);

        /// @brief Record that this widget gained or lost the visual focus copy.
        /// @param focused The new state.
        /// @note The ONLY state write of the focus flag: called exactly from focused_event(), i.e.
        ///       only when the focus AUTHORITY dispatched the event. Emits focused_changed() and
        ///       requests the repaint (state, then signal, then repaint), only on a real change.
        void apply_focused(bool focused);

        /// @brief The owned layout; nullptr means "no layout installed".
        layout_t* _layout = nullptr;
        /// @brief The damage recorded on this widget's subtree, in window coordinates.
        /// @note Lives HERE and not on item_t: an item that is not a widget has no pixels, so it can
        ///       neither record nor clear damage.
        ::hwshqtb::gui::region_t _damage;
        /// @brief Whether the pointer is over this widget (set_hovered(); the presentation state).
        bool _hovered = false;
        /// @brief Whether the focus authority reports the focus on this widget (apply_focused()).
        bool _focused = false;

        /// @brief The scroll container of the tree may move a child's geometry without damage.
        friend class scroll_view_t;
    };
}

#endif
