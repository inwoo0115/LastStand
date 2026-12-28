#include "Dom/JsonObject.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PropertyBindingTypes.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "StateTree.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeConditionBase.h"
#include "StateTreeConsiderationBase.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeNodeBase.h"
#include "StateTreeState.h"
#include "StateTreeTaskBase.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogLSStateTreeEdit, Log, All);

namespace LSStateTreeEdit
{
	using FJsonArray = TArray<TSharedPtr<FJsonValue>>;

	const FString ParametersName = TEXT("Parameters");

	// 컴파일 메시지는 protected라 파생해서 읽음
	struct FCompilerLog : FStateTreeCompilerLog
	{
		const TArray<FStateTreeCompilerLogMessage>& GetMessages() const { return Messages; }
	};

	// JSON 한 개를 트리 한 개에 병합. 오류는 모아서 한 번에 보고
	class FApplier
	{
	public:
		FApplier(UStateTree& InTree, TArray<FString>& InErrors)
			: Tree(InTree)
			, Data(Cast<UStateTreeEditorData>(InTree.EditorData))
			, Errors(InErrors)
		{
		}

		bool Run(const FJsonObject& Spec)
		{
			if (!Data)
			{
				Errors.Add(TEXT("EditorData가 없습니다"));
				return false;
			}

			Data->Modify();
			AddParameters(Spec);
			ApplyNodes(Spec, TEXT("GlobalTasks"), Data->GlobalTasks, *Data, TEXT("Global"));

			const FJsonArray* States = nullptr;
			if (Spec.TryGetArrayField(TEXT("States"), States))
			{
				// 전이가 뒤쪽 상태를 가리킬 수 있어 상태를 먼저 전부 확보
				for (const TSharedPtr<FJsonValue>& Value : *States)
				{
					FindOrAddState(*Value->AsObject());
				}
				for (const TSharedPtr<FJsonValue>& Value : *States)
				{
					ApplyState(*Value->AsObject());
				}
			}

			// 노드가 모두 만들어진 뒤에 연결
			ApplyBindings();
			return Errors.IsEmpty() && Compile();
		}

	private:
		struct FPendingBinding
		{
			FGuid TargetID;
			FString TargetPath;
			FString Source;
			FString Where;
		};

		UStateTreeState* FindState(const FString& Name) const
		{
			UStateTreeState* Found = nullptr;
			Data->VisitHierarchy([&Found, &Name](UStateTreeState& State, UStateTreeState*)
			{
				if (State.Name == FName(*Name))
				{
					Found = &State;
					return EStateTreeVisitor::Break;
				}
				return EStateTreeVisitor::Continue;
			});
			return Found;
		}

		void FindOrAddState(const FJsonObject& Spec)
		{
			const FString Name = Spec.GetStringField(TEXT("Name"));
			if (FindState(Name))
			{
				return;
			}

			FString ParentName;
			Spec.TryGetStringField(TEXT("Parent"), ParentName);
			UStateTreeState* Parent = FindState(ParentName);
			if (!Parent)
			{
				Errors.Add(FString::Printf(TEXT("상태 '%s'가 없고 Parent '%s'도 찾을 수 없습니다"), *Name, *ParentName));
				return;
			}
			Parent->Modify();
			Parent->AddChildState(FName(*Name));
		}

		void ApplyState(const FJsonObject& Spec)
		{
			const FString Name = Spec.GetStringField(TEXT("Name"));
			UStateTreeState* State = FindState(Name);
			if (!State)
			{
				return;	// FindOrAddState에서 이미 보고
			}

			State->Modify();
			const TSharedPtr<FJsonObject>* Properties = nullptr;
			if (Spec.TryGetObjectField(TEXT("Properties"), Properties))
			{
				for (const auto& Pair : (*Properties)->Values)
				{
					FProperty* Property = State->GetClass()->FindPropertyByName(FName(*Pair.Key));
					if (!Property || !Property->HasAnyPropertyFlags(CPF_Edit))
					{
						Errors.Add(FString::Printf(TEXT("[%s] 상태 속성 '%s'가 없습니다"), *Name, *Pair.Key));
						continue;
					}
					ImportValue(*Property, State, *State, *Pair.Value, Name);
				}
			}

			ApplyNodes(Spec, TEXT("EnterConditions"), State->EnterConditions, *State, Name);
			ApplyNodes(Spec, TEXT("Tasks"), State->Tasks, *State, Name);
			ApplyNodes(Spec, TEXT("Considerations"), State->Considerations, *State, Name);
			ApplyTransitions(Spec, *State);
		}

		void ApplyNodes(const FJsonObject& Spec, const TCHAR* Field, TArray<FStateTreeEditorNode>& Nodes, UObject& Owner, const FString& Where)
		{
			const FJsonArray* Specs = nullptr;
			if (!Spec.TryGetArrayField(Field, Specs))
			{
				return;
			}

			// 같은 종류의 n번째 노드끼리 짝지음
			TMap<const UScriptStruct*, int32> UsedCount;
			for (const TSharedPtr<FJsonValue>& Value : *Specs)
			{
				const FJsonObject& NodeSpec = *Value->AsObject();
				const FString TypeName = NodeSpec.GetStringField(TEXT("Type"));
				const UScriptStruct* Type = FindFirstObject<UScriptStruct>(*TypeName, EFindFirstObjectOptions::NativeFirst);
				if (!Type || !Type->IsChildOf(GetBaseType(Field)))
				{
					Errors.Add(FString::Printf(TEXT("[%s] %s에 넣을 수 없는 노드입니다: '%s'"), *Where, Field, *TypeName));
					continue;
				}

				FStateTreeEditorNode& Node = FindOrAddNode(Nodes, *Type, UsedCount.FindOrAdd(Type)++, Owner);
				const FString NodeWhere = Where + TEXT("/") + TypeName;
				ApplyNodeProperties(NodeSpec, Node, Owner, NodeWhere);

				const TSharedPtr<FJsonObject>* Bindings = nullptr;
				if (NodeSpec.TryGetObjectField(TEXT("Bindings"), Bindings))
				{
					for (const auto& Pair : (*Bindings)->Values)
					{
						PendingBindings.Add({ Node.ID, FString(*Pair.Key), Pair.Value->AsString(), NodeWhere });
					}
				}
			}
		}

		static const UScriptStruct* GetBaseType(const FString& Field)
		{
			if (Field == TEXT("EnterConditions"))
			{
				return FStateTreeConditionBase::StaticStruct();
			}
			if (Field == TEXT("Considerations"))
			{
				return FStateTreeConsiderationBase::StaticStruct();
			}
			return FStateTreeTaskBase::StaticStruct();
		}

		static FStateTreeEditorNode& FindOrAddNode(TArray<FStateTreeEditorNode>& Nodes, const UScriptStruct& Type, int32 Ordinal, UObject& Owner)
		{
			for (FStateTreeEditorNode& Existing : Nodes)
			{
				if (Existing.Node.GetScriptStruct() == &Type && Ordinal-- == 0)
				{
					return Existing;
				}
			}

			// 엔진 SetNodeTypeStruct(StateTreeEditorNodeUtils.cpp)와 같은 초기화 순서
			FStateTreeEditorNode& Node = Nodes.AddDefaulted_GetRef();
			Node.ID = FGuid::NewGuid();
			Node.Node.InitializeAs(&Type);
			const FStateTreeNodeBase& Base = Node.Node.Get<FStateTreeNodeBase>();
			if (const UScriptStruct* InstanceType = Cast<const UScriptStruct>(Base.GetInstanceDataType()))
			{
				Node.Instance.InitializeAs(InstanceType);
			}
			else if (const UClass* InstanceClass = Cast<const UClass>(Base.GetInstanceDataType()))
			{
				Node.InstanceObject = NewObject<UObject>(&Owner, InstanceClass);
			}
			if (const UScriptStruct* RuntimeType = Cast<const UScriptStruct>(Base.GetExecutionRuntimeDataType()))
			{
				Node.ExecutionRuntimeData.InitializeAs(RuntimeType);
			}
			else if (const UClass* RuntimeClass = Cast<const UClass>(Base.GetExecutionRuntimeDataType()))
			{
				Node.ExecutionRuntimeDataObject = NewObject<UObject>(&Owner, RuntimeClass);
			}
			return Node;
		}

		void ApplyNodeProperties(const FJsonObject& Spec, FStateTreeEditorNode& Node, UObject& Owner, const FString& Where)
		{
			const TSharedPtr<FJsonObject>* Properties = nullptr;
			if (!Spec.TryGetObjectField(TEXT("Properties"), Properties))
			{
				return;
			}

			const FStateTreeDataView Instance = Node.GetInstance();
			for (const auto& Pair : (*Properties)->Values)
			{
				const FName PropertyName(*Pair.Key);

				// 인스턴스 데이터 우선, 없으면 노드 본체 (Integer Compare의 Operator 등)
				FProperty* Property = Instance.IsValid() ? Instance.GetStruct()->FindPropertyByName(PropertyName) : nullptr;
				if (Property)
				{
					if (ImportValue(*Property, Instance.GetMutableMemory(), Owner, *Pair.Value, Where))
					{
						NotifyInstanceChanged(Node, *Property);
					}
					continue;
				}

				Property = Node.Node.GetScriptStruct()->FindPropertyByName(PropertyName);
				if (!Property)
				{
					Errors.Add(FString::Printf(TEXT("[%s] 속성 '%s'가 없습니다"), *Where, *Pair.Key));
					continue;
				}
				ImportValue(*Property, Node.Node.GetMutableMemory(), Owner, *Pair.Value, Where);
			}
		}

		// 디테일 패널 편집과 같은 후처리 (Run Env Query가 QueryConfig를 채움)
		static void NotifyInstanceChanged(FStateTreeEditorNode& Node, FProperty& Property)
		{
			FEditPropertyChain Chain;
			Chain.AddHead(&Property);
			FPropertyChangedEvent Event(&Property);
			FPropertyChangedChainEvent ChainEvent(Chain, Event);
			Node.Node.GetMutable<FStateTreeNodeBase>().PostEditInstanceDataChangeChainProperty(ChainEvent, Node.GetInstance());
		}

		// 디테일 패널 복사/붙여넣기와 같은 텍스트 형식. 값이 실제로 바뀌면 true
		bool ImportValue(const FProperty& Property, void* Container, UObject& Owner, const FJsonValue& Value, const FString& Where)
		{
			FString Text;
			void* Address = Property.ContainerPtrToValuePtr<void>(Container);
			FString Before;
			Property.ExportTextItem_Direct(Before, Address, nullptr, nullptr, PPF_None);

			if (!Value.TryGetString(Text) || !Property.ImportText_Direct(*Text, Address, &Owner, PPF_None))
			{
				Errors.Add(FString::Printf(TEXT("[%s] '%s'에 값 '%s'를 넣을 수 없습니다"), *Where, *Property.GetName(), *Text));
				return false;
			}

			FString After;
			Property.ExportTextItem_Direct(After, Address, nullptr, nullptr, PPF_None);
			return Before != After;
		}

		void ApplyTransitions(const FJsonObject& Spec, UStateTreeState& State)
		{
			const FJsonArray* Specs = nullptr;
			if (!Spec.TryGetArrayField(TEXT("Transitions"), Specs))
			{
				return;
			}

			for (const TSharedPtr<FJsonValue>& Value : *Specs)
			{
				const FJsonObject& Item = *Value->AsObject();
				const FString TriggerName = Item.GetStringField(TEXT("Trigger"));
				const FString TargetName = Item.GetStringField(TEXT("Target"));
				const int64 Trigger = StaticEnum<EStateTreeTransitionTrigger>()->GetValueByNameString(TriggerName);
				const UStateTreeState* Target = FindState(TargetName);

				FString TagName;
				Item.TryGetStringField(TEXT("EventTag"), TagName);
				const FGameplayTag Tag = TagName.IsEmpty() ? FGameplayTag() : FGameplayTag::RequestGameplayTag(FName(*TagName), false);

				if (Trigger == INDEX_NONE || !Target || (!TagName.IsEmpty() && !Tag.IsValid()))
				{
					Errors.Add(FString::Printf(TEXT("[%s] 전이가 잘못됐습니다: %s -> %s %s"), *State.Name.ToString(), *TriggerName, *TargetName, *TagName));
					continue;
				}

				const EStateTreeTransitionTrigger TriggerValue = static_cast<EStateTreeTransitionTrigger>(Trigger);
				const bool bExists = State.Transitions.ContainsByPredicate([&](const FStateTreeTransition& Transition)
				{
					return Transition.Trigger == TriggerValue && Transition.State.ID == Target->ID && Transition.RequiredEvent.Tag == Tag;
				});
				if (!bExists)
				{
					State.AddTransition(TriggerValue, Tag, EStateTreeTransitionType::GotoState, Target);
				}
			}
		}

		void AddParameters(const FJsonObject& Spec)
		{
			const TSharedPtr<FJsonObject>* Parameters = nullptr;
			if (!Spec.TryGetObjectField(TEXT("Parameters"), Parameters))
			{
				return;
			}

			TArray<UE::PropertyBinding::FPropertyCreationDescriptor> Descs;
			for (const auto& Pair : (*Parameters)->Values)
			{
				const FName Name(*Pair.Key);
				if (Data->GetRootParametersPropertyBag().FindPropertyDescByName(Name))
				{
					continue;
				}

				const FString TypeName = Pair.Value->AsString();
				UE::PropertyBinding::FPropertyCreationDescriptor& Desc = Descs.AddDefaulted_GetRef();
				if (TypeName == TEXT("Vector"))
				{
					Desc.PropertyDesc = FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Struct, TBaseStructure<FVector>::Get());
				}
				else if (TypeName == TEXT("Actor"))
				{
					Desc.PropertyDesc = FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Object, AActor::StaticClass());
				}
				else if (TypeName == TEXT("Float"))
				{
					Desc.PropertyDesc = FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Float);
				}
				else if (TypeName == TEXT("Bool"))
				{
					Desc.PropertyDesc = FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Bool);
				}
				else
				{
					Descs.Pop();
					Errors.Add(FString::Printf(TEXT("파라미터 '%s': 지원하지 않는 타입 '%s'"), *Name.ToString(), *TypeName));
				}
			}

			if (!Descs.IsEmpty())
			{
				Data->CreateRootProperties(Descs);
			}
		}

		// "Parameters.X" 또는 "<Global Task 타입>.X"
		bool MakeSourcePath(const FString& Source, FPropertyBindingPath& OutPath) const
		{
			FString OwnerName;
			FString Path;
			if (!Source.Split(TEXT("."), &OwnerName, &Path))
			{
				return false;
			}

			if (OwnerName == ParametersName)
			{
				OutPath.SetStructID(Data->GetRootParametersGuid());
				return OutPath.FromString(Path);
			}

			const FStateTreeEditorNode* Node = Data->GlobalTasks.FindByPredicate([&OwnerName](const FStateTreeEditorNode& Item)
			{
				return Item.Node.IsValid() && Item.Node.GetScriptStruct()->GetName() == OwnerName;
			});
			if (!Node)
			{
				return false;
			}
			OutPath.SetStructID(Node->ID);
			return OutPath.FromString(Path);
		}

		bool ResolvePath(const FPropertyBindingPath& Path) const
		{
			FPropertyBindingDataView View;
			TArray<FPropertyBindingPathIndirection> Indirections;
			return Data->GetBindingDataViewByID(Path.GetStructID(), View) && Path.ResolveIndirectionsWithValue(View, Indirections);
		}

		void ApplyBindings()
		{
			for (const FPendingBinding& Binding : PendingBindings)
			{
				FPropertyBindingPath SourcePath;
				FPropertyBindingPath TargetPath(Binding.TargetID);
				if (!MakeSourcePath(Binding.Source, SourcePath) || !TargetPath.FromString(Binding.TargetPath)
					|| !ResolvePath(SourcePath) || !ResolvePath(TargetPath))
				{
					Errors.Add(FString::Printf(TEXT("[%s] 바인딩을 찾을 수 없습니다: %s <- %s"), *Binding.Where, *Binding.TargetPath, *Binding.Source));
					continue;
				}
				// 같은 대상의 기존 바인딩은 AddBinding이 교체. 타입이 안 맞으면 컴파일에서 걸림
				Data->AddPropertyBinding(SourcePath, TargetPath);
			}
		}

		bool Compile()
		{
			FCompilerLog Log;
			const bool bCompiled = UStateTreeEditingSubsystem::CompileStateTree(&Tree, Log);
			for (const FStateTreeCompilerLogMessage& Message : Log.GetMessages())
			{
				const FString StateName = Message.State ? Message.State->Name.ToString() : FString(TEXT("Global"));
				if (Message.Severity <= EMessageSeverity::Error)
				{
					Errors.Add(FString::Printf(TEXT("[%s] 컴파일: %s"), *StateName, *Message.Message));
				}
				else
				{
					UE_LOG(LogLSStateTreeEdit, Warning, TEXT("[%s] %s"), *StateName, *Message.Message);
				}
			}
			if (!bCompiled && Errors.IsEmpty())
			{
				Errors.Add(TEXT("컴파일 실패"));
			}
			return bCompiled && Errors.IsEmpty();
		}

		UStateTree& Tree;
		UStateTreeEditorData* Data = nullptr;
		TArray<FString>& Errors;
		TArray<FPendingBinding> PendingBindings;
	};

	void ReportErrors(const TArray<FString>& Errors)
	{
		for (const FString& Error : Errors)
		{
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("%s"), *Error);
		}
	}

	void Apply(const TArray<FString>& Args)
	{
		if (Args.IsEmpty())
		{
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("사용법: LS.StateTree.Apply <파일.json> [-save]"));
			return;
		}

		// 파일 이름만 받아 Docs/StateTree 밖은 읽지 않음
		const FString SpecPath = FPaths::ProjectDir() / TEXT("Docs/StateTree") / FPaths::GetCleanFilename(Args[0]);
		FString Text;
		TSharedPtr<FJsonObject> Spec;
		if (!FFileHelper::LoadFileToString(Text, *SpecPath)
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Spec) || !Spec)
		{
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("JSON을 읽을 수 없습니다: %s"), *SpecPath);
			return;
		}

		UStateTree* Tree = LoadObject<UStateTree>(nullptr, *Spec->GetStringField(TEXT("Asset")));
		if (!Tree)
		{
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("StateTree를 찾을 수 없습니다"));
			return;
		}
		if (GEditor->PlayWorld || !GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorsForAsset(Tree).IsEmpty())
		{
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("PIE를 끝내고 StateTree 창을 닫은 뒤 실행하세요"));
			return;
		}

		// 복사본에 먼저 적용 — 오류가 있으면 원본은 그대로
		TArray<FString> Errors;
		const TStrongObjectPtr<UStateTree> Trial(DuplicateObject<UStateTree>(Tree, GetTransientPackage()));
		if (!FApplier(*Trial, Errors).Run(*Spec))
		{
			ReportErrors(Errors);
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("적용하지 않음: 오류 %d개"), Errors.Num());
			return;
		}
		if (!Args.Contains(TEXT("-save")))
		{
			UE_LOG(LogLSStateTreeEdit, Display, TEXT("검사 통과 (저장 안 함): %s"), *Tree->GetPathName());
			return;
		}

		if (!FApplier(*Tree, Errors).Run(*Spec))
		{
			ReportErrors(Errors);
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("원본 적용 실패, 저장하지 않음. 에셋을 Reload 하세요"));
			return;
		}
		Tree->MarkPackageDirty();
		const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Tree->GetPackage() }, false);
		UE_LOG(LogLSStateTreeEdit, Display, TEXT("적용 완료, 저장 %s: %s"), bSaved ? TEXT("성공") : TEXT("실패"), *Tree->GetPathName());
	}

	// 기본값과 다른 편집 가능 속성만 출력
	void DumpProperties(const UStruct& Type, const void* Memory, const void* Defaults, FJsonObject& Out)
	{
		for (TFieldIterator<FProperty> It(&Type); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->Identical_InContainer(Memory, Defaults))
			{
				FString Text;
				It->ExportText_InContainer(0, Text, Memory, Defaults, nullptr, PPF_None);
				Out.SetStringField(It->GetName(), Text);
			}
		}
	}

	FString DescribeSource(const UStateTreeEditorData& Data, const FPropertyBindingPath& Path)
	{
		if (Path.GetStructID() == Data.GetRootParametersGuid())
		{
			return ParametersName + TEXT(".") + Path.ToString();
		}
		for (const FStateTreeEditorNode& Node : Data.GlobalTasks)
		{
			if (Node.ID == Path.GetStructID() && Node.Node.IsValid())
			{
				return Node.Node.GetScriptStruct()->GetName() + TEXT(".") + Path.ToString();
			}
		}
		return Path.GetStructID().ToString() + TEXT(".") + Path.ToString();
	}

	FJsonArray DumpNodes(const UStateTreeEditorData& Data, const TArray<FStateTreeEditorNode>& Nodes)
	{
		FJsonArray Out;
		for (const FStateTreeEditorNode& Node : Nodes)
		{
			if (!Node.Node.IsValid())
			{
				continue;
			}

			const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
			for (const FInstancedStruct* Part : { &Node.Node, &Node.Instance })
			{
				if (Part->IsValid())
				{
					const FInstancedStruct Defaults(Part->GetScriptStruct());
					DumpProperties(*Part->GetScriptStruct(), Part->GetMemory(), Defaults.GetMemory(), *Properties);
				}
			}

			const TSharedRef<FJsonObject> Bindings = MakeShared<FJsonObject>();
			for (const FStateTreePropertyPathBinding& Binding : Data.EditorBindings.GetBindings())
			{
				if (Binding.GetTargetPath().GetStructID() == Node.ID)
				{
					Bindings->SetStringField(Binding.GetTargetPath().ToString(), DescribeSource(Data, Binding.GetSourcePath()));
				}
			}

			const TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("Type"), Node.Node.GetScriptStruct()->GetName());
			Item->SetObjectField(TEXT("Properties"), Properties);
			Item->SetObjectField(TEXT("Bindings"), Bindings);
			Out.Add(MakeShared<FJsonValueObject>(Item));
		}
		return Out;
	}

	void Dump(const TArray<FString>& Args)
	{
		const UStateTree* Tree = Args.IsEmpty() ? nullptr : LoadObject<UStateTree>(nullptr, *Args[0]);
		const UStateTreeEditorData* Data = Tree ? Cast<UStateTreeEditorData>(Tree->EditorData) : nullptr;
		if (!Data)
		{
			UE_LOG(LogLSStateTreeEdit, Error, TEXT("사용법: LS.StateTree.Dump <에셋 경로>"));
			return;
		}

		const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
		if (const UPropertyBag* Bag = Data->GetRootParametersPropertyBag().GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& Desc : Bag->GetPropertyDescs())
			{
				Parameters->SetStringField(Desc.Name.ToString(), Desc.ValueTypeObject ? Desc.ValueTypeObject->GetName() : UEnum::GetValueAsString(Desc.ValueType));
			}
		}

		FJsonArray States;
		Data->VisitHierarchy([Data, &States](UStateTreeState& State, UStateTreeState* Parent)
		{
			const TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("Name"), State.Name.ToString());
			Item->SetStringField(TEXT("Parent"), Parent ? Parent->Name.ToString() : FString());

			const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
			Properties->SetNumberField(TEXT("Weight"), State.Weight);
			Properties->SetStringField(TEXT("SelectionBehavior"), StaticEnum<EStateTreeStateSelectionBehavior>()->GetNameStringByValue(static_cast<int64>(State.SelectionBehavior)));
			Properties->SetStringField(TEXT("TasksCompletion"), StaticEnum<EStateTreeTaskCompletionType>()->GetNameStringByValue(static_cast<int64>(State.TasksCompletion)));
			Item->SetObjectField(TEXT("Properties"), Properties);
			Item->SetArrayField(TEXT("EnterConditions"), DumpNodes(*Data, State.EnterConditions));
			Item->SetArrayField(TEXT("Tasks"), DumpNodes(*Data, State.Tasks));
			Item->SetArrayField(TEXT("Considerations"), DumpNodes(*Data, State.Considerations));

			FJsonArray Transitions;
			for (const FStateTreeTransition& Transition : State.Transitions)
			{
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("Trigger"), StaticEnum<EStateTreeTransitionTrigger>()->GetNameStringByValue(static_cast<int64>(Transition.Trigger)));
				Entry->SetStringField(TEXT("Target"), Transition.State.Name.ToString());
				Entry->SetStringField(TEXT("EventTag"), Transition.RequiredEvent.Tag.IsValid() ? Transition.RequiredEvent.Tag.ToString() : FString());
				Transitions.Add(MakeShared<FJsonValueObject>(Entry));
			}
			Item->SetArrayField(TEXT("Transitions"), Transitions);
			States.Add(MakeShared<FJsonValueObject>(Item));
			return EStateTreeVisitor::Continue;
		});

		const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("Asset"), Tree->GetPathName());
		Root->SetObjectField(TEXT("Parameters"), Parameters);
		Root->SetArrayField(TEXT("GlobalTasks"), DumpNodes(*Data, Data->GlobalTasks));
		Root->SetArrayField(TEXT("States"), States);

		FString Text;
		FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
		const FString OutPath = FPaths::ProjectSavedDir() / TEXT("StateTree") / Tree->GetName() + TEXT(".json");
		const bool bWritten = FFileHelper::SaveStringToFile(Text, *OutPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogLSStateTreeEdit, Display, TEXT("출력 %s: %s"), bWritten ? TEXT("완료") : TEXT("실패"), *OutPath);
	}

	FAutoConsoleCommand ApplyCommand(
		TEXT("LS.StateTree.Apply"),
		TEXT("Merge Docs/StateTree/<file>.json into a StateTree. Checks only unless -save is given."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Apply));

	FAutoConsoleCommand DumpCommand(
		TEXT("LS.StateTree.Dump"),
		TEXT("Write a StateTree to Saved/StateTree/<name>.json."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Dump));
}
