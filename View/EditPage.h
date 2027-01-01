#pragma once
#include "EntryTags.h"

namespace view
{
	class EditPage
	{
	public:
		EditPage(Ui& ui, Toast& toast, vl::Ptr<gacpass::ICodeBookViewModel> viewModel,
			EntryTags& entryTags, vl::Ptr<gacpass::ITagViewModel> tags);

		void Open(vl::Ptr<gacpass::ICode> code);
		void Leave(std::function<void()> next = {});
		void Clear();
		bool IsOpen() const { return edit != nullptr; }
		bool IsNew() const { return IsOpen() && isNew; }
		double FooterHeight() const { return footerHeight; }
		void Build(const Rect& area);

	private:
		friend struct WindowTest;
		struct Input
		{
			Field field;
			vl::WString original;

			Input(Ui& ui, Font font, int size) : field(ui, font, size) {}
			void Load(const vl::WString& text);
			bool IsChanged() { return field.GetText() != original; }
		};
		struct Reference
		{
			vl::Ptr<gacpass::IReference> source;
			Input* input;
		};
		struct Password
		{
			vl::WString value;
			i18n::Id label = i18n::Id::RestoreSaved;
			vl::vint bits = 0;
		};

		void AddReference(vl::Ptr<gacpass::IReference> source = nullptr);
		void Changed();
		void Discard();
		void Save();
		enum class Replacement { Typing, Roll, Restore };
		void Remember(Replacement reason);
		void Roll();
		bool Copy(const vl::WString& value);
		void Restore();
		vl::WString SuggestedName();
		vl::WString PreviewCode(int64_t now);
		int Strength();
		vl::WString StrengthMessage(int level);
		void DrawPassword(const Rect& rect, bool mask);
		void Row(const std::string& id, i18n::Id label, Input& input, Rect rect, const vl::WString& hint);
		double BuildReferences(double x, double y, double width);
		void Slider(const std::string& id, const vl::WString& label, const Rect& rect, vl::vint minimum, vl::vint maximum, vl::vint& value);

		Ui& ui;
		Toast& toast;
		vl::Ptr<gacpass::ICodeBookViewModel> viewModel;
		EntryTags& entryTags;
		vl::Ptr<gacpass::ITagViewModel> tags;
		vl::Ptr<gacpass::IEditCodeViewModel> edit;
		std::vector<gacpass::Tag> originalTags;
		TagInput::Draft draft;
		bool isNew = false, titleMissing = false, dirty = false, asking = false;
		std::function<void()> pending;
		double footerHeight = 0;

		Input title, username, password, key;
		std::vector<std::unique_ptr<Input>> contents;
		std::vector<Reference> references;
		bool options = false, keyBlurred = false;
		vl::vint length = 20, special = 3;
		Password current;
		std::vector<Password> backups;
		bool typing = false;
		int64_t rolls = 0;
	};
}
